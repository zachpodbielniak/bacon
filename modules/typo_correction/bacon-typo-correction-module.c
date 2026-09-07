/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-typo-correction-module.c - "Did you mean...?" typo suggestions
 *
 * This module implements BaconErrorHandler to suggest close command
 * matches when a command is not found (exit code 127).  Uses
 * Damerau-Levenshtein distance to find the closest known commands,
 * with interactive correction and result caching.
 *
 * Features:
 *   - Damerau-Levenshtein distance (adds transposition)
 *   - Top-3 candidate suggestions
 *   - Interactive prompt: Y/n/a(lways)
 *   - Result caching in a GHashTable
 *   - BaconStartupShutdown to capture the shell reference
 *   - BaconCompletionProvider for command name completion
 *   - LOW priority so other error handlers run first
 */

#define BACON_COMPILATION
#include "bacon-typo-correction-module.h"
#include <interfaces/bacon-error-handler.h>
#include <interfaces/bacon-startup-shutdown.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-shell.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

/* ── constants ─────────────────────────────────────────────────────── */

#define MAX_CANDIDATES  3   /* show up to N suggestions */
#define MAX_DISTANCE    3   /* only suggest if distance < this */

/* ── private types ─────────────────────────────────────────────────── */

typedef struct
{
	gchar *name;
	guint  distance;
} Candidate;

typedef struct
{
	const gchar *target;
	GPtrArray   *candidates;  /* (element-type Candidate) sorted best-first */
} MatchContext;

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconTypoCorrectionModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;          /* captured on startup, NOT owned */
	GHashTable  *cache;          /* (gchar* -> GPtrArray* of gchar*) */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_typo_correction_module_error_handler_init(BaconErrorHandlerInterface *iface);
static void bacon_typo_correction_module_startup_shutdown_init(BaconStartupShutdownInterface *iface);
static void bacon_typo_correction_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconTypoCorrectionModule, bacon_typo_correction_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_ERROR_HANDLER,
                          bacon_typo_correction_module_error_handler_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
                          bacon_typo_correction_module_startup_shutdown_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_typo_correction_module_completion_provider_init))

/* ── Damerau-Levenshtein distance ──────────────────────────────────── */

/*
 * damerau_levenshtein_distance:
 *
 * Computes the Damerau-Levenshtein edit distance between two strings.
 * This extends standard Levenshtein with transposition of adjacent
 * characters as a single operation (cost 1).
 *
 * Uses a full (s_len+1)x(t_len+1) matrix because the transposition
 * check needs access to d[i-2][j-2].
 */
static guint
damerau_levenshtein_distance(const gchar *s, const gchar *t)
{
	guint s_len, t_len;
	guint *d;    /* flattened 2D array */
	guint i, j;
	guint result;

	s_len = (guint)strlen(s);
	t_len = (guint)strlen(t);

	if (s_len == 0)
		return t_len;
	if (t_len == 0)
		return s_len;

	/* allocate (s_len+1) x (t_len+1) matrix */
	d = g_new(guint, (s_len + 1) * (t_len + 1));

#define D(r, c) d[(r) * (t_len + 1) + (c)]

	for (i = 0; i <= s_len; i++)
		D(i, 0) = i;
	for (j = 0; j <= t_len; j++)
		D(0, j) = j;

	for (i = 1; i <= s_len; i++)
	{
		for (j = 1; j <= t_len; j++)
		{
			guint cost;
			guint del, ins, sub, val;

			cost = (s[i - 1] == t[j - 1]) ? 0 : 1;

			del = D(i - 1, j) + 1;
			ins = D(i, j - 1) + 1;
			sub = D(i - 1, j - 1) + cost;

			val = MIN(del, MIN(ins, sub));

			/* transposition of adjacent characters */
			if (i > 1 && j > 1 &&
			    s[i - 1] == t[j - 2] &&
			    s[i - 2] == t[j - 1])
			{
				guint trans = D(i - 2, j - 2) + cost;
				val = MIN(val, trans);
			}

			D(i, j) = val;
		}
	}

	result = D(s_len, t_len);

#undef D

	g_free(d);
	return result;
}

/* ── candidate management ──────────────────────────────────────────── */

static void
candidate_free(Candidate *c)
{
	if (c == NULL)
		return;
	g_free(c->name);
	g_free(c);
}

/*
 * insert_candidate:
 *
 * Inserts a candidate into the sorted list (best-first), keeping
 * at most MAX_CANDIDATES entries.  Deduplicates by name.
 */
static void
insert_candidate(MatchContext *ctx, const gchar *name, guint dist)
{
	guint i;
	Candidate *c;

	/* reject if worse than our threshold */
	if (dist >= MAX_DISTANCE)
		return;

	/* check for duplicates */
	for (i = 0; i < ctx->candidates->len; i++)
	{
		Candidate *existing = g_ptr_array_index(ctx->candidates, i);
		if (strcmp(existing->name, name) == 0)
			return;
	}

	/* if we're full and this is worse than the worst, skip */
	if (ctx->candidates->len >= MAX_CANDIDATES)
	{
		Candidate *worst;

		worst = g_ptr_array_index(ctx->candidates,
		                          ctx->candidates->len - 1);
		if (dist >= worst->distance)
			return;
	}

	c = g_new(Candidate, 1);
	c->name = g_strdup(name);
	c->distance = dist;

	/* find insertion point (sorted ascending by distance) */
	for (i = 0; i < ctx->candidates->len; i++)
	{
		Candidate *existing = g_ptr_array_index(ctx->candidates, i);
		if (dist < existing->distance)
			break;
	}

	g_ptr_array_insert(ctx->candidates, (gint)i, c);

	/* trim to MAX_CANDIDATES */
	while (ctx->candidates->len > MAX_CANDIDATES)
	{
		g_ptr_array_remove_index(ctx->candidates,
		                         ctx->candidates->len - 1);
	}
}

/* ── command scanning ──────────────────────────────────────────────── */

static void
check_builtin_cb(gpointer key, gpointer value, gpointer user_data)
{
	MatchContext *ctx = user_data;
	const gchar *name = (const gchar *)key;
	guint dist;

	(void)value;

	dist = damerau_levenshtein_distance(ctx->target, name);
	insert_candidate(ctx, name, dist);
}

/*
 * scan_path_commands:
 *
 * Scores executable names on the *shell's* PATH against the mistyped
 * command.  Uses bacon_shell_list_path_commands() so this is the same
 * cached listing tab completion uses, not a process-PATH readdir
 * (and not g_getenv("PATH"), which ignored the shell environment).
 */
static void
scan_path_commands(MatchContext *ctx, BaconShell *shell)
{
	GPtrArray *names;
	guint i;

	if (shell == NULL)
		return;

	names = bacon_shell_list_path_commands(shell);
	if (names == NULL)
		return;

	for (i = 0; i < names->len; i++)
	{
		const gchar *entry;
		guint dist;

		entry = g_ptr_array_index(names, i);
		dist = damerau_levenshtein_distance(ctx->target, entry);
		if (dist < MAX_DISTANCE)
			insert_candidate(ctx, entry, dist);
	}
}

/*
 * find_candidates:
 *
 * Builds a list of candidate corrections for the given command.
 * Checks the cache first.  Returns a GPtrArray of gchar* (names),
 * owned by the caller.
 */
static GPtrArray *
find_candidates(BaconTypoCorrectionModule *mod, const gchar *cmd)
{
	GPtrArray *cached;
	GPtrArray *names;
	MatchContext ctx;
	guint i;

	/* check cache */
	cached = g_hash_table_lookup(mod->cache, cmd);
	if (cached != NULL)
	{
		names = g_ptr_array_new_with_free_func(g_free);
		for (i = 0; i < cached->len; i++)
			g_ptr_array_add(names, g_strdup(g_ptr_array_index(cached, i)));
		return names;
	}

	/* build candidates */
	ctx.target = cmd;
	ctx.candidates = g_ptr_array_new_with_free_func(
	    (GDestroyNotify)candidate_free);

	/* check builtins via the shell captured on startup */
	if (mod->shell != NULL)
		bacon_shell_foreach_builtin(mod->shell, check_builtin_cb, &ctx);

	/* scan PATH directories */
	scan_path_commands(&ctx, mod->shell);

	/* extract names for the result and cache */
	names = g_ptr_array_new_with_free_func(g_free);
	for (i = 0; i < ctx.candidates->len; i++)
	{
		Candidate *c = g_ptr_array_index(ctx.candidates, i);
		g_ptr_array_add(names, g_strdup(c->name));
	}

	/* store in cache */
	if (names->len > 0)
	{
		GPtrArray *cache_entry;

		cache_entry = g_ptr_array_new_with_free_func(g_free);
		for (i = 0; i < names->len; i++)
		{
			g_ptr_array_add(cache_entry,
			                g_strdup(g_ptr_array_index(names, i)));
		}
		g_hash_table_insert(mod->cache, g_strdup(cmd), cache_entry);
	}

	g_ptr_array_unref(ctx.candidates);

	return names;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_typo_correction_module_activate(BaconModule *module)
{
	BaconTypoCorrectionModule *self = BACON_TYPO_CORRECTION_MODULE(module);

	self->cache = g_hash_table_new_full(g_str_hash, g_str_equal,
	    g_free, (GDestroyNotify)g_ptr_array_unref);

	/* set LOW priority so other error handlers run first */
	bacon_module_set_priority(module, BACON_MODULE_PRIORITY_LOW);

	return TRUE;
}

static void
bacon_typo_correction_module_deactivate(BaconModule *module)
{
	BaconTypoCorrectionModule *self = BACON_TYPO_CORRECTION_MODULE(module);

	g_clear_pointer(&self->cache, g_hash_table_unref);
	self->shell = NULL;
}

static const gchar *
bacon_typo_correction_module_get_name(BaconModule *module)
{
	(void)module;
	return "typo_correction";
}

static const gchar *
bacon_typo_correction_module_get_description(BaconModule *module)
{
	(void)module;
	return "Suggests close command matches when a command is not found";
}

/* ── BaconStartupShutdown ──────────────────────────────────────────── */

static void
bacon_typo_correction_module_on_startup(BaconStartupShutdown *self,
                                        gpointer             shell)
{
	BaconTypoCorrectionModule *mod = BACON_TYPO_CORRECTION_MODULE(self);

	/* capture the shell reference — do NOT own/ref it, the shell
	 * outlives all modules */
	mod->shell = BACON_SHELL(shell);
}

static void
bacon_typo_correction_module_on_shutdown(BaconStartupShutdown *self,
                                         gpointer             shell)
{
	BaconTypoCorrectionModule *mod = BACON_TYPO_CORRECTION_MODULE(self);

	(void)shell;

	mod->shell = NULL;
}

static void
bacon_typo_correction_module_startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_typo_correction_module_on_startup;
	iface->on_shutdown = bacon_typo_correction_module_on_shutdown;
}

/* ── BaconErrorHandler ─────────────────────────────────────────────── */


/*
 * Pick the stage that actually failed to resolve.
 *
 * The shell resolves pipeline stages in order, calling
 * bacon_pipeline_stage_set_executable() on each one it resolves, so by
 * the time this error hook runs the failing stage is the first one that
 * still has no executable.  Reading stages[0] unconditionally named the
 * wrong command for any multi-stage pipeline -- `echo hi | nosuchcmd`
 * reported "command not found: echo".
 */
static BaconPipelineStage *
failing_stage(GPtrArray *stages)
{
	guint i;

	for (i = 0; i < stages->len; i++)
	{
		BaconPipelineStage *st;

		st = g_ptr_array_index(stages, i);
		if (bacon_pipeline_stage_get_executable(st) == NULL)
			return st;
	}

	return g_ptr_array_index(stages, 0);
}

/*
 * read_correction_answer:
 *
 * Read a one-line Y/n answer from the terminal.  This used to call
 * readline() while the REPL already owns readline: Ctrl+C set
 * rl_done, the event hook replaced the line with "", and empty was
 * treated as the default Yes — so the suggested command ran anyway.
 *
 * fgets() does not share that state.  SIGINT makes it return NULL
 * (EINTR); we consume the interrupt so the next prompt does not
 * also think it was cancelled.
 */
static gchar *
read_correction_answer(const gchar *prompt)
{
	gchar buf[128];
	gchar *nl;

	fputs(prompt, stderr);
	fflush(stderr);

	if (fgets(buf, sizeof(buf), stdin) == NULL) {
		(void)bacon_shell_consume_interrupt();
		return NULL;
	}

	nl = strchr(buf, '\n');
	if (nl != NULL)
		*nl = '\0';

	return g_strdup(buf);
}

static gboolean
bacon_typo_correction_module_handle_error(BaconErrorHandler *self,
                                          gpointer          pipeline,
                                          const GError     *error,
                                          gint              exit_code)
{
	BaconTypoCorrectionModule *mod = BACON_TYPO_CORRECTION_MODULE(self);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	GPtrArray *candidates;
	guint i;

	(void)error;

	/* only handle "command not found" (exit code 127) */
	if (exit_code != BACON_EXIT_NOT_FOUND)
		return FALSE;

	/*
	 * The correction prompt reads the terminal.  Under `bacon -c`, a
	 * script, or piped stdin there is nobody to answer it: the prompt
	 * was printed into the output and the shell blocked on a read that
	 * never returned, hanging any script that mistyped a command.
	 * Decline instead, so the shell reports "command not found".
	 */
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
		return FALSE;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = failing_stage(stages);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || cmd[0] == '\0')
		return FALSE;

	/* find candidates */
	candidates = find_candidates(mod, cmd);

	if (candidates == NULL || candidates->len == 0)
	{
		g_clear_pointer(&candidates, g_ptr_array_unref);
		return FALSE;
	}

	/* display suggestion(s) */
	if (candidates->len == 1)
	{
		const gchar *suggestion;
		gchar *prompt;
		gchar *answer;

		suggestion = g_ptr_array_index(candidates, 0);

		g_printerr("bacon: command not found: %s\n", cmd);

		prompt = g_strdup_printf("Did you mean '%s'? [Y/n/a] ",
		                         suggestion);
		answer = read_correction_answer(prompt);
		g_free(prompt);

		if (answer == NULL)
		{
			/* EOF or Ctrl+C — do not run the suggestion */
			g_ptr_array_unref(candidates);
			return TRUE;
		}

		if (answer[0] == '\0' || answer[0] == 'y' || answer[0] == 'Y')
		{
			/* rebuild the full command line with corrected name */
			if (mod->shell != NULL)
			{
				GString *full_cmd;

				full_cmd = g_string_new(suggestion);
				for (i = 1; i < argv->len; i++)
				{
					g_string_append_c(full_cmd, ' ');
					g_string_append(full_cmd,
					    g_ptr_array_index(argv, i));
				}
				bacon_shell_execute_line(mod->shell, full_cmd->str);
				g_string_free(full_cmd, TRUE);
			}
		}
		else if (answer[0] == 'a' || answer[0] == 'A')
		{
			/* run AND save as alias */
			if (mod->shell != NULL)
			{
				GString *full_cmd;
				gchar *alias_cmd;

				/* save alias: typo -> corrected */
				alias_cmd = g_strdup_printf("alias %s=%s",
				                            cmd, suggestion);
				bacon_shell_execute_line(mod->shell, alias_cmd);
				g_free(alias_cmd);

				/* run the corrected command */
				full_cmd = g_string_new(suggestion);
				for (i = 1; i < argv->len; i++)
				{
					g_string_append_c(full_cmd, ' ');
					g_string_append(full_cmd,
					    g_ptr_array_index(argv, i));
				}
				bacon_shell_execute_line(mod->shell, full_cmd->str);
				g_string_free(full_cmd, TRUE);
			}
		}
		/* else 'n' — do nothing */

		g_free(answer);
	}
	else
	{
		/* multiple candidates: show numbered list and prompt */
		const gchar *best;
		gchar *prompt;
		gchar *answer;

		g_printerr("bacon: command not found: %s\n", cmd);
		g_printerr("Did you mean one of these?\n");

		for (i = 0; i < candidates->len; i++)
		{
			g_printerr("  %u) %s\n", i + 1,
			           (const gchar *)g_ptr_array_index(candidates, i));
		}

		best = g_ptr_array_index(candidates, 0);

		prompt = g_strdup_printf("Run '%s'? [Y/n/a/2/3] ", best);
		answer = read_correction_answer(prompt);
		g_free(prompt);

		if (answer == NULL)
		{
			g_ptr_array_unref(candidates);
			return TRUE;
		}

		if (answer[0] == 'n' || answer[0] == 'N')
		{
			/* do nothing */
		}
		else
		{
			const gchar *chosen;
			gboolean save_alias;

			save_alias = FALSE;
			chosen = best;  /* default to best match */

			if (answer[0] == 'a' || answer[0] == 'A')
			{
				save_alias = TRUE;
			}
			else if (answer[0] >= '1' &&
			         answer[0] <= '0' + (gchar)candidates->len)
			{
				guint idx;

				idx = (guint)(answer[0] - '1');
				chosen = g_ptr_array_index(candidates, idx);
			}
			else if (answer[0] != '\0' &&
			         answer[0] != 'y' && answer[0] != 'Y')
			{
				/* unrecognised input, skip */
				g_free(answer);
				g_ptr_array_unref(candidates);
				return TRUE;
			}

			if (mod->shell != NULL)
			{
				GString *full_cmd;

				if (save_alias)
				{
					gchar *alias_cmd;

					alias_cmd = g_strdup_printf("alias %s=%s",
					                            cmd, chosen);
					bacon_shell_execute_line(mod->shell, alias_cmd);
					g_free(alias_cmd);
				}

				full_cmd = g_string_new(chosen);
				for (i = 1; i < argv->len; i++)
				{
					g_string_append_c(full_cmd, ' ');
					g_string_append(full_cmd,
					    g_ptr_array_index(argv, i));
				}
				bacon_shell_execute_line(mod->shell, full_cmd->str);
				g_string_free(full_cmd, TRUE);
			}
		}

		g_free(answer);
	}

	g_ptr_array_unref(candidates);

	return TRUE;
}

static void
bacon_typo_correction_module_error_handler_init(BaconErrorHandlerInterface *iface)
{
	iface->handle_error = bacon_typo_correction_module_handle_error;
}

/* ── BaconCompletionProvider ───────────────────────────────────────── */

/*
 * The completion provider offers fuzzy command-name suggestions for
 * partial command input.  This helps catch typos during tab completion
 * rather than at execution time.
 */
static GPtrArray *
bacon_typo_correction_module_complete(BaconCompletionProvider *provider,
                                      const gchar             *line,
                                      guint                    cursor_pos)
{
	BaconTypoCorrectionModule *mod = BACON_TYPO_CORRECTION_MODULE(provider);
	const gchar *trimmed;
	GPtrArray *candidates;

	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* skip leading whitespace */
	trimmed = line;
	while (*trimmed == ' ' || *trimmed == '\t')
		trimmed++;

	if (*trimmed == '\0')
		return NULL;

	/* only complete command position (no spaces = first word) */
	if (strchr(trimmed, ' ') != NULL)
		return NULL;

	/* too short to meaningfully correct */
	if (strlen(trimmed) < 2)
		return NULL;

	candidates = find_candidates(mod, trimmed);

	if (candidates == NULL || candidates->len == 0)
	{
		g_clear_pointer(&candidates, g_ptr_array_unref);
		return NULL;
	}

	return candidates;
}

static void
bacon_typo_correction_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_typo_correction_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_typo_correction_module_finalize(GObject *object)
{
	BaconTypoCorrectionModule *self = BACON_TYPO_CORRECTION_MODULE(object);

	g_clear_pointer(&self->cache, g_hash_table_unref);
	self->shell = NULL;

	G_OBJECT_CLASS(bacon_typo_correction_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_typo_correction_module_class_init(BaconTypoCorrectionModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_typo_correction_module_finalize;

	module_class->activate        = bacon_typo_correction_module_activate;
	module_class->deactivate      = bacon_typo_correction_module_deactivate;
	module_class->get_name        = bacon_typo_correction_module_get_name;
	module_class->get_description = bacon_typo_correction_module_get_description;
}

static void
bacon_typo_correction_module_init(BaconTypoCorrectionModule *self)
{
	self->shell = NULL;
	self->cache = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_TYPO_CORRECTION_MODULE;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-typo-correction-module.c - "Did you mean...?" typo suggestions
 *
 * This module implements BaconErrorHandler to suggest close command
 * matches when a command is not found (exit code 127).  Uses
 * Levenshtein distance to find the closest known command.
 */

#define BACON_COMPILATION
#include "bacon-typo-correction-module.h"
#include <interfaces/bacon-error-handler.h>
#include <core/bacon-shell.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconTypoCorrectionModule
{
	BaconModule  parent_instance;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_typo_correction_module_error_handler_init(BaconErrorHandlerInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconTypoCorrectionModule, bacon_typo_correction_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_ERROR_HANDLER,
                          bacon_typo_correction_module_error_handler_init))

/* ── Levenshtein distance helper ───────────────────────────────────── */

/*
 * levenshtein_distance:
 *
 * Computes the Levenshtein edit distance between two strings using
 * the standard O(n*m) dynamic programming approach with a single
 * row buffer for space efficiency.
 */
static guint
levenshtein_distance(const gchar *s, const gchar *t)
{
	guint  s_len, t_len;
	guint *row;
	guint  i, j;
	guint  result;

	s_len = (guint)strlen(s);
	t_len = (guint)strlen(t);

	if (s_len == 0)
		return t_len;
	if (t_len == 0)
		return s_len;

	row = g_new(guint, t_len + 1);

	for (j = 0; j <= t_len; j++)
		row[j] = j;

	for (i = 1; i <= s_len; i++)
	{
		guint prev = row[0];
		row[0] = i;

		for (j = 1; j <= t_len; j++)
		{
			guint cost;
			guint val;
			guint del;
			guint ins;
			guint sub;

			cost = (s[i - 1] == t[j - 1]) ? 0 : 1;

			del = row[j] + 1;
			ins = row[j - 1] + 1;
			sub = prev + cost;

			val = MIN(del, MIN(ins, sub));
			prev = row[j];
			row[j] = val;
		}
	}

	result = row[t_len];
	g_free(row);
	return result;
}

/* ── helper: collect known commands ───────────────────────────────── */

typedef struct
{
	const gchar *target;
	guint        best_distance;
	gchar       *best_match;
} MatchContext;

static void
check_builtin_cb(gpointer key, gpointer value, gpointer user_data)
{
	MatchContext *ctx = user_data;
	const gchar *name = (const gchar *)key;
	guint dist;

	(void)value;

	dist = levenshtein_distance(ctx->target, name);
	if (dist < ctx->best_distance)
	{
		g_free(ctx->best_match);
		ctx->best_match = g_strdup(name);
		ctx->best_distance = dist;
	}
}

/*
 * scan_path_commands:
 *
 * Scans each directory in $PATH for executables, computing
 * Levenshtein distance against the target command name.
 */
static void
scan_path_commands(MatchContext *ctx)
{
	const gchar *path_env;
	gchar **dirs;
	gchar **dir_iter;

	path_env = g_getenv("PATH");
	if (path_env == NULL)
		return;

	dirs = g_strsplit(path_env, ":", -1);

	for (dir_iter = dirs; *dir_iter != NULL; dir_iter++)
	{
		GDir *dir;
		const gchar *entry;

		dir = g_dir_open(*dir_iter, 0, NULL);
		if (dir == NULL)
			continue;

		while ((entry = g_dir_read_name(dir)) != NULL)
		{
			guint dist;
			gchar *full_path;

			dist = levenshtein_distance(ctx->target, entry);
			if (dist < ctx->best_distance)
			{
				full_path = g_build_filename(*dir_iter, entry, NULL);
				if (g_file_test(full_path, G_FILE_TEST_IS_EXECUTABLE))
				{
					g_free(ctx->best_match);
					ctx->best_match = g_strdup(entry);
					ctx->best_distance = dist;
				}
				g_free(full_path);
			}
		}

		g_dir_close(dir);
	}

	g_strfreev(dirs);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_typo_correction_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_typo_correction_module_deactivate(BaconModule *module)
{
	(void)module;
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

/* ── BaconErrorHandler ─────────────────────────────────────────────── */

static gboolean
bacon_typo_correction_module_handle_error(BaconErrorHandler *self,
                                          gpointer          pipeline,
                                          const GError     *error,
                                          gint              exit_code)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	MatchContext ctx;
	BaconShell *shell;

	(void)self;
	(void)error;

	/* only handle "command not found" (exit code 127) */
	if (exit_code != BACON_EXIT_NOT_FOUND)
		return FALSE;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || cmd[0] == '\0')
		return FALSE;

	/* search builtins and PATH for close matches */
	ctx.target = cmd;
	ctx.best_distance = 3;  /* only suggest if distance <= 2 */
	ctx.best_match = NULL;

	/* check builtins via the shell singleton — get it from module manager */
	shell = bacon_shell_new(BACON_FLAG_NONE);
	if (shell != NULL)
	{
		bacon_shell_foreach_builtin(shell, check_builtin_cb, &ctx);
		g_object_unref(shell);
	}

	/* scan PATH directories */
	scan_path_commands(&ctx);

	if (ctx.best_match != NULL)
	{
		g_printerr("bacon: command not found: %s. Did you mean '%s'?\n",
		           cmd, ctx.best_match);
		g_free(ctx.best_match);
		return TRUE;
	}

	return FALSE;
}

static void
bacon_typo_correction_module_error_handler_init(BaconErrorHandlerInterface *iface)
{
	iface->handle_error = bacon_typo_correction_module_handle_error;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_typo_correction_module_finalize(GObject *object)
{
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
	(void)self;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_TYPO_CORRECTION_MODULE;
}

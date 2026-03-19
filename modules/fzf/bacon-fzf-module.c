/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-fzf-module.c - Fuzzy finder integration
 *
 * This module extends BaconModule and implements:
 *   - BaconCommandInterceptor:  intercepts Ctrl+R/Ctrl+T/Alt+C style
 *                                 commands for fuzzy search via fzf
 *
 * Intercepted pseudo-commands:
 *   __fzf_history   - fuzzy history search (Ctrl+R binding)
 *   __fzf_file      - file picker (Ctrl+T binding)
 *   __fzf_cd        - directory jump (Alt+C binding)
 *
 * Uses g_spawn_sync() to run fzf and capture the selection.
 */

#define BACON_COMPILATION
#include "bacon-fzf-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-startup-shutdown.h>
#include <core/bacon-shell.h>
#include <core/bacon-history.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <stdio.h>
#include <readline/readline.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconFzfModule
{
	BaconModule  parent_instance;

	gchar       *fzf_path;     /* resolved path to fzf binary */
	gboolean     available;    /* TRUE if fzf was found */
	BaconShell  *shell;        /* weak ref */
};

/* ── static global for readline callbacks ──────────────────────────── */

static BaconFzfModule *_fzf_instance = NULL;

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_fzf_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_fzf_module_startup_shutdown_init(BaconStartupShutdownInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconFzfModule, bacon_fzf_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
	                      bacon_fzf_module_command_interceptor_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_fzf_module_startup_shutdown_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * run_fzf_with_input:
 *
 * Spawns fzf with @input piped to stdin and optional extra @args.
 * Returns the selected line (trimmed) or %NULL on cancel/error.
 */
static gchar *
run_fzf_with_input(BaconFzfModule *self, const gchar *input,
                   const gchar *args)
{
	gchar  *cmdline;
	gchar  *out = NULL;
	gint    status;
	gchar **argv;
	gint    argc;
	gint    stdin_fd;
	gint    stdout_fd;
	GPid    pid;
	GError *error = NULL;
	gssize  written;
	gchar   buf[4096];
	GString *output;
	gssize  nread;

	if (args != NULL)
		cmdline = g_strdup_printf("%s %s", self->fzf_path, args);
	else
		cmdline = g_strdup(self->fzf_path);

	if (!g_shell_parse_argv(cmdline, &argc, &argv, &error))
	{
		g_free(cmdline);
		g_clear_error(&error);
		return NULL;
	}
	g_free(cmdline);

	if (!g_spawn_async_with_pipes(NULL, argv, NULL,
	                              G_SPAWN_SEARCH_PATH |
	                              G_SPAWN_DO_NOT_REAP_CHILD,
	                              NULL, NULL, &pid,
	                              &stdin_fd, &stdout_fd, NULL,
	                              &error))
	{
		g_strfreev(argv);
		g_clear_error(&error);
		return NULL;
	}
	g_strfreev(argv);

	/* write input to fzf's stdin */
	if (input != NULL)
	{
		written = write(stdin_fd, input, strlen(input));
		(void)written;
	}
	close(stdin_fd);

	/* read fzf's stdout */
	output = g_string_new(NULL);
	while ((nread = read(stdout_fd, buf, sizeof(buf) - 1)) > 0)
	{
		buf[nread] = '\0';
		g_string_append(output, buf);
	}
	close(stdout_fd);

	/* wait for fzf to exit */
	waitpid(pid, &status, 0);
	g_spawn_close_pid(pid);

	out = g_string_free(output, FALSE);
	if (out != NULL)
		g_strstrip(out);

	/* fzf returns 130 on cancel, 1 on no match */
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 ||
	    out == NULL || out[0] == '\0')
	{
		g_free(out);
		return NULL;
	}

	return out;
}

/*
 * build_history_input:
 *
 * Builds a newline-separated string of all history entries
 * (most recent first) for piping to fzf.
 */
static gchar *
build_history_input(BaconShell *shell)
{
	BaconHistory *history;
	GString *buf;
	guint len;
	guint i;

	history = bacon_shell_get_history(shell);
	if (history == NULL)
		return g_strdup("");

	len = bacon_history_get_length(history);
	if (len == 0)
		return g_strdup("");

	buf = g_string_sized_new(len * 40);

	/* iterate from most recent to oldest */
	for (i = len; i > 0; i--)
	{
		const gchar *entry = bacon_history_get(history, i - 1);
		if (entry != NULL)
		{
			g_string_append(buf, entry);
			g_string_append_c(buf, '\n');
		}
	}

	return g_string_free(buf, FALSE);
}

/* ── readline keybinding callbacks ─────────────────────────────────── */

/*
 * fzf_ctrl_r_handler:
 *
 * Readline callback for Ctrl+R: fuzzy history search via fzf.
 * The selected command is placed into the readline buffer for editing.
 *
 * We must exit readline's raw mode (rl_deprep_terminal) before
 * running fzf, since fzf needs to set up its own terminal modes
 * via /dev/tty.  After fzf returns, we re-enter readline's mode
 * and force a full redisplay.
 *
 * DO NOT call rl_save_prompt + rl_redisplay here — readline's
 * wrap-offset tracking crashes on prompts with invisible chars
 * (e.g. starship ANSI escapes).
 */
static int
fzf_ctrl_r_handler(int count, int key)
{
	BaconFzfModule *self;
	gchar *hist_input;
	gchar *selection;

	(void)count;
	(void)key;

	self = _fzf_instance;
	if (self == NULL || !self->available || self->shell == NULL)
		return 0;

	hist_input = build_history_input(self->shell);

	/* Exit readline's raw mode so fzf can control the terminal */
	rl_deprep_terminal();

	selection = run_fzf_with_input(self, hist_input, "--height=40% --reverse --scheme=history");
	g_free(hist_input);

	/* Re-enter readline's terminal mode */
	rl_prep_terminal(0);

	if (selection != NULL)
	{
		rl_replace_line(selection, 0);
		rl_point = (int)strlen(selection);
		g_free(selection);
	}

	/* Force complete redraw of prompt + line */
	rl_forced_update_display();
	return 0;
}

/*
 * fzf_ctrl_t_handler:
 *
 * Readline callback for Ctrl+T: file picker via fzf.
 * The selected file path is inserted at the current cursor position.
 */
static int
fzf_ctrl_t_handler(int count, int key)
{
	BaconFzfModule *self;
	gchar *find_output = NULL;
	gint find_status;
	gchar *selection;

	(void)count;
	(void)key;

	self = _fzf_instance;
	if (self == NULL || !self->available)
		return 0;

	if (!g_spawn_command_line_sync(
		"find . -maxdepth 5 -not -path '*/.git/*' 2>/dev/null",
		&find_output, NULL, &find_status, NULL))
	{
		return 0;
	}

	rl_deprep_terminal();

	selection = run_fzf_with_input(self, find_output, "--height=40% --reverse");
	g_free(find_output);

	rl_prep_terminal(0);

	if (selection != NULL)
	{
		rl_insert_text(selection);
		g_free(selection);
	}

	rl_forced_update_display();
	return 0;
}

/*
 * fzf_alt_c_handler:
 *
 * Readline callback for Alt+C: directory jump via fzf.
 * The selected directory replaces the line with "cd <selection>".
 */
static int
fzf_alt_c_handler(int count, int key)
{
	BaconFzfModule *self;
	gchar *find_output = NULL;
	gint find_status;
	gchar *selection;

	(void)count;
	(void)key;

	self = _fzf_instance;
	if (self == NULL || !self->available)
		return 0;

	if (!g_spawn_command_line_sync(
		"find . -maxdepth 5 -type d -not -path '*/.git/*' 2>/dev/null",
		&find_output, NULL, &find_status, NULL))
	{
		return 0;
	}

	rl_deprep_terminal();

	selection = run_fzf_with_input(self, find_output, "--height=40% --reverse");
	g_free(find_output);

	rl_prep_terminal(0);

	if (selection != NULL)
	{
		gchar *cd_cmd = g_strdup_printf("cd %s", selection);
		rl_replace_line(cd_cmd, 0);
		rl_point = (int)strlen(cd_cmd);
		g_free(cd_cmd);
		g_free(selection);
	}

	rl_forced_update_display();
	return 0;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_fzf_module_activate(BaconModule *module)
{
	BaconFzfModule *self = BACON_FZF_MODULE(module);

	self->fzf_path = g_find_program_in_path("fzf");
	self->available = (self->fzf_path != NULL);

	if (!self->available)
		g_warning("fzf module: 'fzf' binary not found in PATH");

	return self->available;
}

static void
bacon_fzf_module_deactivate(BaconModule *module)
{
	BaconFzfModule *self = BACON_FZF_MODULE(module);

	g_clear_pointer(&self->fzf_path, g_free);
	self->available = FALSE;
	self->shell     = NULL;
}

static const gchar *
bacon_fzf_module_get_name(BaconModule *module)
{
	(void)module;
	return "fzf";
}

static const gchar *
bacon_fzf_module_get_description(BaconModule *module)
{
	(void)module;
	return "Fuzzy finder integration (history, files, directories)";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

/*
 * get_first_word:
 *
 * Extracts the command name (first word) from the pipeline.
 */
static const gchar *
get_first_word(gpointer pipeline)
{
	BaconPipeline *pl = BACON_PIPELINE(pipeline);
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;

	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return NULL;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return NULL;

	return g_ptr_array_index(argv, 0);
}

static gboolean
bacon_fzf_module_intercept_command(BaconCommandInterceptor *interceptor,
                                   gpointer                pipeline,
                                   gint                   *exit_code)
{
	BaconFzfModule *self = BACON_FZF_MODULE(interceptor);
	const gchar *cmd;
	gchar *selection;

	if (!self->available)
		return FALSE;

	cmd = get_first_word(pipeline);
	if (cmd == NULL)
		return FALSE;

	if (strcmp(cmd, "__fzf_history") == 0)
	{
		/* Ctrl+R: fuzzy history search */
		gchar *hist_input;

		if (self->shell == NULL)
		{
			*exit_code = 1;
			return TRUE;
		}

		hist_input = build_history_input(self->shell);
		selection = run_fzf_with_input(self, hist_input, "--height=40% --reverse");
		g_free(hist_input);

		if (selection != NULL)
		{
			bacon_shell_execute_line(self->shell, selection);
			g_free(selection);
			*exit_code = 0;
		}
		else
		{
			*exit_code = 130;
		}
		return TRUE;
	}
	else if (strcmp(cmd, "__fzf_file") == 0)
	{
		/* Ctrl+T: file picker */
		gchar *find_output = NULL;
		gint   find_status;

		if (!g_spawn_command_line_sync("find . -maxdepth 5 -not -path '*/.git/*' 2>/dev/null",
		                               &find_output, NULL, &find_status, NULL))
		{
			*exit_code = 1;
			return TRUE;
		}

		selection = run_fzf_with_input(self, find_output, "--height=40% --reverse");
		g_free(find_output);

		if (selection != NULL)
		{
			g_print("%s\n", selection);
			g_free(selection);
			*exit_code = 0;
		}
		else
		{
			*exit_code = 130;
		}
		return TRUE;
	}
	else if (strcmp(cmd, "__fzf_cd") == 0)
	{
		/* Alt+C: directory jump */
		gchar *find_output = NULL;
		gint   find_status;

		if (!g_spawn_command_line_sync("find . -maxdepth 5 -type d -not -path '*/.git/*' 2>/dev/null",
		                               &find_output, NULL, &find_status, NULL))
		{
			*exit_code = 1;
			return TRUE;
		}

		selection = run_fzf_with_input(self, find_output, "--height=40% --reverse");
		g_free(find_output);

		if (selection != NULL && self->shell != NULL)
		{
			gchar *cd_cmd = g_strdup_printf("cd %s", selection);
			bacon_shell_execute_line(self->shell, cd_cmd);
			g_free(cd_cmd);
			g_free(selection);
			*exit_code = 0;
		}
		else
		{
			g_free(selection);
			*exit_code = 130;
		}
		return TRUE;
	}

	return FALSE;
}

static void
bacon_fzf_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_fzf_module_intercept_command;
}

/* ── BaconStartupShutdown ─────────────────────────────────────────── */

static void
bacon_fzf_module_on_startup(BaconStartupShutdown *iface,
                            gpointer              shell)
{
	BaconFzfModule *self = BACON_FZF_MODULE(iface);

	self->shell = BACON_SHELL(shell);
	_fzf_instance = self;

	/* Bind fzf keybindings only if fzf is available */
	if (self->available)
	{
		rl_bind_keyseq("\\C-r", fzf_ctrl_r_handler);
		rl_bind_keyseq("\\C-t", fzf_ctrl_t_handler);
		rl_bind_keyseq("\\ec", fzf_alt_c_handler);
	}
}

static void
bacon_fzf_module_on_shutdown(BaconStartupShutdown *iface,
                             gpointer              shell)
{
	(void)shell;
	(void)iface;

	_fzf_instance = NULL;

	/* Restore default Ctrl+R (reverse history search) */
	rl_bind_keyseq("\\C-r", rl_named_function("reverse-search-history"));
	rl_bind_keyseq("\\C-t", (rl_command_func_t *)NULL);
	rl_bind_keyseq("\\ec", (rl_command_func_t *)NULL);
}

static void
bacon_fzf_module_startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_fzf_module_on_startup;
	iface->on_shutdown = bacon_fzf_module_on_shutdown;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_fzf_module_finalize(GObject *object)
{
	BaconFzfModule *self = BACON_FZF_MODULE(object);

	g_free(self->fzf_path);

	G_OBJECT_CLASS(bacon_fzf_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_fzf_module_class_init(BaconFzfModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_fzf_module_finalize;

	module_class->activate        = bacon_fzf_module_activate;
	module_class->deactivate      = bacon_fzf_module_deactivate;
	module_class->get_name        = bacon_fzf_module_get_name;
	module_class->get_description = bacon_fzf_module_get_description;
}

static void
bacon_fzf_module_init(BaconFzfModule *self)
{
	self->fzf_path  = NULL;
	self->available = FALSE;
	self->shell     = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_FZF_MODULE;
}

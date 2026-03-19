/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-clipboard-module.c - Pipeline clipboard integration
 *
 * This module implements BaconCommandInterceptor to provide a `clip`
 * builtin command.  `clip` copies stdin to the system clipboard and
 * `clip paste` outputs clipboard contents to stdout.  Detects
 * Wayland vs X11 and uses the appropriate clipboard tool.
 */

#define BACON_COMPILATION
#include "bacon-clipboard-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconClipboardModule
{
	BaconModule  parent_instance;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_clipboard_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_clipboard_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconClipboardModule, bacon_clipboard_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          bacon_clipboard_module_command_interceptor_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_clipboard_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

typedef enum
{
	CLIP_BACKEND_NONE,
	CLIP_BACKEND_WAYLAND,
	CLIP_BACKEND_X11
} ClipBackend;

static ClipBackend
detect_backend(void)
{
	if (g_getenv("WAYLAND_DISPLAY") != NULL)
		return CLIP_BACKEND_WAYLAND;

	if (g_getenv("DISPLAY") != NULL)
		return CLIP_BACKEND_X11;

	return CLIP_BACKEND_NONE;
}

static const gchar *
get_copy_command(ClipBackend backend)
{
	switch (backend)
	{
	case CLIP_BACKEND_WAYLAND:
		return "wl-copy";
	case CLIP_BACKEND_X11:
		return "xclip -selection clipboard";
	default:
		return NULL;
	}
}

static const gchar *
get_paste_command(ClipBackend backend)
{
	switch (backend)
	{
	case CLIP_BACKEND_WAYLAND:
		return "wl-paste";
	case CLIP_BACKEND_X11:
		return "xclip -selection clipboard -o";
	default:
		return NULL;
	}
}

/*
 * read_stdin_to_string:
 *
 * Reads all available data from stdin into a GString.
 * Returns a newly-allocated string (caller frees).
 */
static gchar *
read_stdin_to_string(void)
{
	GString *buf;
	gchar chunk[4096];
	gssize n;

	if (isatty(STDIN_FILENO))
		return NULL;

	buf = g_string_new(NULL);

	while ((n = read(STDIN_FILENO, chunk, sizeof(chunk))) > 0)
		g_string_append_len(buf, chunk, n);

	if (buf->len == 0)
	{
		g_string_free(buf, TRUE);
		return NULL;
	}

	return g_string_free(buf, FALSE);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_clipboard_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_clipboard_module_deactivate(BaconModule *module)
{
	(void)module;
}

static const gchar *
bacon_clipboard_module_get_name(BaconModule *module)
{
	(void)module;
	return "clipboard";
}

static const gchar *
bacon_clipboard_module_get_description(BaconModule *module)
{
	(void)module;
	return "Pipeline clipboard integration (clip/clip paste)";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_clipboard_module_intercept_command(BaconCommandInterceptor *self,
                                        gpointer                pipeline,
                                        gint                   *exit_code)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	ClipBackend backend;

	(void)self;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, stages->len - 1);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "clip") != 0)
		return FALSE;

	/* clip --help / clip -h */
	{
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);

			if (arg != NULL &&
			    (strcmp(arg, "--help") == 0 ||
			     strcmp(arg, "-h") == 0))
			{
				g_print("clip - clipboard integration\n"
				        "\n"
				        "Usage:\n"
				        "  echo \"text\" | clip     "
				        "Copy stdin to system clipboard\n"
				        "  clip paste              "
				        "Output clipboard contents to stdout\n"
				        "  clip --help             "
				        "Show this help\n"
				        "\n"
				        "Examples:\n"
				        "  echo \"hello world\" | clip\n"
				        "  clip paste\n"
				        "  cat file.txt | clip\n"
				        "  clip paste > output.txt\n"
				        "\n"
				        "Auto-detects Wayland (wl-copy/wl-paste)"
				        " vs X11 (xclip).\n");
				*exit_code = 0;
				return TRUE;
			}
		}
	}

	backend = detect_backend();
	if (backend == CLIP_BACKEND_NONE)
	{
		g_printerr("clip: no display server detected "
		           "(neither WAYLAND_DISPLAY nor DISPLAY is set)\n");
		*exit_code = 1;
		return TRUE;
	}

	/* clip paste — output clipboard contents */
	if (argv->len >= 2)
	{
		const gchar *subcmd = g_ptr_array_index(argv, 1);

		if (strcmp(subcmd, "paste") == 0)
		{
			const gchar *paste_cmd;
			gchar *out = NULL;
			gint status;

			paste_cmd = get_paste_command(backend);
			if (!g_spawn_command_line_sync(paste_cmd, &out,
			                              NULL, &status, NULL))
			{
				g_printerr("clip: failed to run %s\n", paste_cmd);
				g_free(out);
				*exit_code = 1;
				return TRUE;
			}

			if (out != NULL)
			{
				g_print("%s", out);
				g_free(out);
			}

			*exit_code = g_spawn_check_wait_status(status, NULL) ? 0 : 1;
			return TRUE;
		}

		g_printerr("clip: unknown subcommand '%s' "
		           "(usage: clip or clip paste)\n", subcmd);
		*exit_code = 1;
		return TRUE;
	}

	/* clip — copy stdin to clipboard */
	{
		gchar *input;
		const gchar *copy_cmd;
		gchar *child_out = NULL;
		gchar *child_err = NULL;
		gint status;
		gchar **child_argv;
		GPid child_pid;
		gint stdin_fd;
		GError *err = NULL;

		input = read_stdin_to_string();
		if (input == NULL)
		{
			g_printerr("clip: no input on stdin\n");
			*exit_code = 1;
			return TRUE;
		}

		copy_cmd = get_copy_command(backend);

		if (!g_spawn_command_line_sync(copy_cmd, NULL, NULL,
		                              &status, NULL))
		{
			/*
			 * g_spawn_command_line_sync doesn't provide stdin,
			 * so we need to use the lower-level spawn API.
			 */
		}

		/* Use g_spawn_async_with_pipes to feed stdin */
		child_argv = g_strsplit(copy_cmd, " ", -1);

		if (!g_spawn_async_with_pipes(NULL, child_argv, NULL,
		                              G_SPAWN_SEARCH_PATH |
		                              G_SPAWN_STDOUT_TO_DEV_NULL |
		                              G_SPAWN_STDERR_TO_DEV_NULL,
		                              NULL, NULL,
		                              &child_pid, &stdin_fd,
		                              NULL, NULL, &err))
		{
			g_printerr("clip: failed to run %s: %s\n",
			           copy_cmd, err->message);
			g_error_free(err);
			g_strfreev(child_argv);
			g_free(input);
			*exit_code = 1;
			return TRUE;
		}

		g_strfreev(child_argv);

		/* write input to the clipboard tool's stdin */
		{
			gssize written;
			gsize total = strlen(input);
			gsize offset = 0;

			while (offset < total)
			{
				written = write(stdin_fd, input + offset,
				                total - offset);
				if (written <= 0)
					break;
				offset += (gsize)written;
			}
		}

		close(stdin_fd);
		g_free(input);

		/* wait for child */
		g_spawn_close_pid(child_pid);

		(void)child_out;
		(void)child_err;

		*exit_code = 0;
		return TRUE;
	}
}

static void
bacon_clipboard_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_clipboard_module_intercept_command;
}

/* ── BaconCompletionProvider ──────────────────────────────────────── */

static GPtrArray *
bacon_clipboard_module_complete(BaconCompletionProvider *provider,
                                const gchar            *line,
                                guint                   cursor_pos)
{
	GPtrArray *results;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* "clip " with trailing space — complete subcommands */
	if (g_str_has_prefix(line, "clip "))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("paste"));
		return results;
	}

	/* partial "clip" or shorter prefix like "cli" */
	if (strcmp(line, "clip") == 0 ||
	    (*line != '\0' && g_str_has_prefix("clip", line)))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("clip"));
		return results;
	}

	return NULL;
}

static void
bacon_clipboard_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_clipboard_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_clipboard_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_clipboard_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_clipboard_module_class_init(BaconClipboardModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_clipboard_module_finalize;

	module_class->activate        = bacon_clipboard_module_activate;
	module_class->deactivate      = bacon_clipboard_module_deactivate;
	module_class->get_name        = bacon_clipboard_module_get_name;
	module_class->get_description = bacon_clipboard_module_get_description;
}

static void
bacon_clipboard_module_init(BaconClipboardModule *self)
{
	(void)self;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_CLIPBOARD_MODULE;
}

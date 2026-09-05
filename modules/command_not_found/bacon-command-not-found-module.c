/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command-not-found-module.c - Package manager suggestions
 *
 * This module implements BaconErrorHandler to suggest which package
 * to install when a command is not found.  On Fedora, queries dnf
 * to find which package provides the missing command.  Results are
 * cached in a GHashTable to avoid repeated dnf lookups.
 */

#define BACON_COMPILATION
#include "bacon-command-not-found-module.h"
#include <interfaces/bacon-error-handler.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconCommandNotFoundModule
{
	BaconModule  parent_instance;

	GHashTable  *cache;  /* gchar* command -> gchar* package (or "") */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_command_not_found_module_error_handler_init(BaconErrorHandlerInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconCommandNotFoundModule, bacon_command_not_found_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_ERROR_HANDLER,
                          bacon_command_not_found_module_error_handler_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * query_dnf_provides:
 *
 * Queries dnf to find which package provides a given command.
 * Returns a newly-allocated package name, or %NULL if not found.
 */
static gchar *
query_dnf_provides(const gchar *command)
{
	gchar *cmdline;
	gchar *out = NULL;
	gchar *err = NULL;
	gint   status;
	gchar *package = NULL;
	gchar **lines;
	gchar **line_iter;

	cmdline = g_strdup_printf("dnf provides '*/bin/%s' -q -C 2>/dev/null",
	                          command);

	if (!g_spawn_command_line_sync(cmdline, &out, &err, &status, NULL))
	{
		g_free(cmdline);
		g_free(out);
		g_free(err);
		return NULL;
	}
	g_free(cmdline);
	g_free(err);

	if (out == NULL || out[0] == '\0')
	{
		g_free(out);
		return NULL;
	}

	/*
	 * dnf provides output format (first line of each match):
	 *   package-name-version.arch : Description
	 * We want just the package name before the first '-' that
	 * precedes a version number, but a simpler approach is to
	 * take everything up to the first ' : ' on the first
	 * non-empty line, then strip the version suffix.
	 */
	lines = g_strsplit(out, "\n", -1);
	g_free(out);

	for (line_iter = lines; *line_iter != NULL; line_iter++)
	{
		gchar *line;
		gchar *colon_pos;
		gchar *dash_pos;
		gchar *candidate;

		line = g_strstrip(*line_iter);
		if (line[0] == '\0')
			continue;

		/* skip lines that start with "Last metadata" or similar info */
		if (g_str_has_prefix(line, "Last metadata") ||
		    g_str_has_prefix(line, "Repo "))
			continue;

		colon_pos = strstr(line, " : ");
		if (colon_pos != NULL)
			candidate = g_strndup(line, (gsize)(colon_pos - line));
		else
			candidate = g_strdup(line);

		g_strstrip(candidate);

		/*
		 * Strip the version-release.arch suffix.
		 * Format: name-version-release.arch
		 * Find the last '-' that's followed by a digit.
		 */
		dash_pos = strrchr(candidate, '-');
		if (dash_pos != NULL && dash_pos > candidate)
		{
			gchar *prev_dash;
			*dash_pos = '\0';

			prev_dash = strrchr(candidate, '-');
			if (prev_dash != NULL && prev_dash > candidate &&
			    g_ascii_isdigit(*(prev_dash + 1)))
			{
				*prev_dash = '\0';
			}
		}

		if (candidate[0] != '\0')
		{
			package = candidate;
			break;
		}

		g_free(candidate);
	}

	g_strfreev(lines);
	return package;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_command_not_found_module_activate(BaconModule *module)
{
	BaconCommandNotFoundModule *self = BACON_COMMAND_NOT_FOUND_MODULE(module);

	self->cache = g_hash_table_new_full(g_str_hash, g_str_equal,
	                                    g_free, g_free);
	return TRUE;
}

static void
bacon_command_not_found_module_deactivate(BaconModule *module)
{
	BaconCommandNotFoundModule *self = BACON_COMMAND_NOT_FOUND_MODULE(module);

	g_clear_pointer(&self->cache, g_hash_table_destroy);
}

static const gchar *
bacon_command_not_found_module_get_name(BaconModule *module)
{
	(void)module;
	return "command_not_found";
}

static const gchar *
bacon_command_not_found_module_get_description(BaconModule *module)
{
	(void)module;
	return "Suggests which package to install for missing commands";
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

static gboolean
bacon_command_not_found_module_handle_error(BaconErrorHandler *self,
                                           gpointer          pipeline,
                                           const GError     *error,
                                           gint              exit_code)
{
	BaconCommandNotFoundModule *mod = BACON_COMMAND_NOT_FOUND_MODULE(self);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	const gchar *cached;
	gchar *package;

	(void)error;

	/* only handle "command not found" (exit code 127) */
	if (exit_code != BACON_EXIT_NOT_FOUND)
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

	/* check cache first */
	if (mod->cache != NULL)
	{
		cached = g_hash_table_lookup(mod->cache, cmd);
		if (cached != NULL)
		{
			if (cached[0] == '\0')
				return FALSE;  /* previously looked up, not found */

			g_printerr("The program '%s' is not installed. "
			           "Install with: sudo dnf install %s\n",
			           cmd, cached);
			return TRUE;
		}
	}

	/* query dnf */
	package = query_dnf_provides(cmd);

	if (mod->cache != NULL)
	{
		g_hash_table_insert(mod->cache,
		                    g_strdup(cmd),
		                    package != NULL ? g_strdup(package) : g_strdup(""));
	}

	if (package != NULL)
	{
		g_printerr("The program '%s' is not installed. "
		           "Install with: sudo dnf install %s\n",
		           cmd, package);
		g_free(package);
		return TRUE;
	}

	return FALSE;
}

static void
bacon_command_not_found_module_error_handler_init(BaconErrorHandlerInterface *iface)
{
	iface->handle_error = bacon_command_not_found_module_handle_error;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_command_not_found_module_finalize(GObject *object)
{
	BaconCommandNotFoundModule *self = BACON_COMMAND_NOT_FOUND_MODULE(object);

	g_clear_pointer(&self->cache, g_hash_table_destroy);

	G_OBJECT_CLASS(bacon_command_not_found_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_command_not_found_module_class_init(BaconCommandNotFoundModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_command_not_found_module_finalize;

	module_class->activate        = bacon_command_not_found_module_activate;
	module_class->deactivate      = bacon_command_not_found_module_deactivate;
	module_class->get_name        = bacon_command_not_found_module_get_name;
	module_class->get_description = bacon_command_not_found_module_get_description;
}

static void
bacon_command_not_found_module_init(BaconCommandNotFoundModule *self)
{
	self->cache = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_COMMAND_NOT_FOUND_MODULE;
}

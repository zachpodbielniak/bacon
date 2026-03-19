/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bookmarks-module.c - Directory bookmarks
 *
 * This module extends BaconModule and implements:
 *   - BaconCommandInterceptor:  intercepts bookmark add/go/list/rm
 *   - BaconCompletionProvider:  tab-completes bookmark names
 *
 * Bookmarks are stored as NAME=PATH lines in
 * ~/.local/share/bacon/bookmarks.
 */

#define BACON_COMPILATION
#include "bacon-bookmarks-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-shell.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconBookmarksModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;         /* weak ref */

	/* maps bookmark name -> directory path */
	GHashTable  *bookmarks;
	gchar       *bookmarks_path;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_bookmarks_module_command_interceptor_init  (BaconCommandInterceptorInterface  *iface);
static void bacon_bookmarks_module_completion_provider_init  (BaconCompletionProviderInterface  *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconBookmarksModule, bacon_bookmarks_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
	                      bacon_bookmarks_module_command_interceptor_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_bookmarks_module_completion_provider_init))

/* ── helpers: persistence ──────────────────────────────────────────── */

static gchar *
get_bookmarks_path(void)
{
	return g_build_filename(g_get_user_data_dir(), "bacon", "bookmarks", NULL);
}

/*
 * load_bookmarks:
 *
 * Reads NAME=PATH lines from the bookmarks file.
 */
static void
load_bookmarks(BaconBookmarksModule *self)
{
	gchar  *contents = NULL;
	gchar **lines;
	gchar **iter;

	g_hash_table_remove_all(self->bookmarks);

	if (!g_file_get_contents(self->bookmarks_path, &contents, NULL, NULL))
		return;

	lines = g_strsplit(contents, "\n", -1);
	g_free(contents);

	for (iter = lines; *iter != NULL; iter++)
	{
		gchar *eq;

		g_strstrip(*iter);
		if ((*iter)[0] == '\0' || (*iter)[0] == '#')
			continue;

		eq = strchr(*iter, '=');
		if (eq == NULL)
			continue;

		*eq = '\0';
		g_hash_table_insert(self->bookmarks,
		                    g_strdup(*iter),
		                    g_strdup(eq + 1));
	}

	g_strfreev(lines);
}

/*
 * save_bookmarks:
 *
 * Writes all bookmarks to the file as NAME=PATH lines.
 */
static void
save_bookmarks(BaconBookmarksModule *self)
{
	GString *buf;
	GHashTableIter iter;
	gpointer key, value;
	gchar *dir;

	/* ensure parent directory exists */
	dir = g_path_get_dirname(self->bookmarks_path);
	g_mkdir_with_parents(dir, 0755);
	g_free(dir);

	buf = g_string_new(NULL);

	g_hash_table_iter_init(&iter, self->bookmarks);
	while (g_hash_table_iter_next(&iter, &key, &value))
	{
		g_string_append_printf(buf, "%s=%s\n",
		                       (const gchar *)key,
		                       (const gchar *)value);
	}

	g_file_set_contents(self->bookmarks_path, buf->str, buf->len, NULL);
	g_string_free(buf, TRUE);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_bookmarks_module_activate(BaconModule *module)
{
	BaconBookmarksModule *self = BACON_BOOKMARKS_MODULE(module);

	self->bookmarks_path = get_bookmarks_path();
	load_bookmarks(self);

	return TRUE;
}

static void
bacon_bookmarks_module_deactivate(BaconModule *module)
{
	BaconBookmarksModule *self = BACON_BOOKMARKS_MODULE(module);

	g_hash_table_remove_all(self->bookmarks);
	g_clear_pointer(&self->bookmarks_path, g_free);
	self->shell = NULL;
}

static const gchar *
bacon_bookmarks_module_get_name(BaconModule *module)
{
	(void)module;
	return "bookmarks";
}

static const gchar *
bacon_bookmarks_module_get_description(BaconModule *module)
{
	(void)module;
	return "Directory bookmarks (add, go, list, rm)";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_bookmarks_module_intercept_command(BaconCommandInterceptor *interceptor,
                                         gpointer                pipeline,
                                         gint                   *exit_code)
{
	BaconBookmarksModule *self = BACON_BOOKMARKS_MODULE(interceptor);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	const gchar *subcmd;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (strcmp(cmd, "bookmark") != 0)
		return FALSE;

	/* --help / -h */
	if (argv->len >= 2)
	{
		const gchar *arg1 = g_ptr_array_index(argv, 1);

		if (strcmp(arg1, "--help") == 0 || strcmp(arg1, "-h") == 0)
		{
			g_print("bookmark - directory bookmarks\n\n"
			        "Usage:\n"
			        "  bookmark add NAME [PATH]   Save bookmark (default: cwd)\n"
			        "  bookmark go NAME           cd to bookmarked directory\n"
			        "  bookmark list              Show all bookmarks\n"
			        "  bookmark rm NAME           Remove a bookmark\n"
			        "  bookmark --help            Show this help\n\n"
			        "Examples:\n"
			        "  bookmark add proj\n"
			        "  bookmark add docs ~/Documents\n"
			        "  bookmark go proj\n"
			        "  bookmark list\n"
			        "  bookmark rm proj\n\n"
			        "Bookmarks are stored in ~/.local/share/bacon/bookmarks\n");
			*exit_code = 0;
			return TRUE;
		}
	}

	if (argv->len < 2)
	{
		g_print("Usage: bookmark <add|go|list|rm> [name] [path]\n"
		        "Try 'bookmark --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	subcmd = g_ptr_array_index(argv, 1);

	if (strcmp(subcmd, "list") == 0)
	{
		GHashTableIter iter;
		gpointer key, value;

		g_hash_table_iter_init(&iter, self->bookmarks);
		while (g_hash_table_iter_next(&iter, &key, &value))
			g_print("  %-20s %s\n", (const gchar *)key, (const gchar *)value);

		*exit_code = 0;
		return TRUE;
	}
	else if (strcmp(subcmd, "add") == 0)
	{
		const gchar *name;
		const gchar *path;
		gchar *cwd;

		if (argv->len < 3)
		{
			g_print("Usage: bookmark add NAME [PATH]\n");
			*exit_code = 1;
			return TRUE;
		}

		name = g_ptr_array_index(argv, 2);
		if (argv->len >= 4)
			path = g_ptr_array_index(argv, 3);
		else
		{
			cwd = g_get_current_dir();
			path = cwd;
		}

		g_hash_table_insert(self->bookmarks,
		                    g_strdup(name),
		                    g_strdup(path));
		save_bookmarks(self);

		g_print("Bookmark '%s' -> %s\n", name, path);

		if (argv->len < 4)
			g_free((gchar *)path);

		*exit_code = 0;
		return TRUE;
	}
	else if (strcmp(subcmd, "go") == 0)
	{
		const gchar *name;
		const gchar *path;

		if (argv->len < 3)
		{
			g_print("Usage: bookmark go NAME\n");
			*exit_code = 1;
			return TRUE;
		}

		name = g_ptr_array_index(argv, 2);
		path = g_hash_table_lookup(self->bookmarks, name);

		if (path == NULL)
		{
			g_printerr("bookmark: '%s' not found\n", name);
			*exit_code = 1;
			return TRUE;
		}

		if (self->shell != NULL)
		{
			gchar *cd_cmd = g_strdup_printf("cd %s", path);
			*exit_code = bacon_shell_execute_line(self->shell, cd_cmd);
			g_free(cd_cmd);
		}
		else
		{
			*exit_code = 1;
		}

		return TRUE;
	}
	else if (strcmp(subcmd, "rm") == 0)
	{
		const gchar *name;

		if (argv->len < 3)
		{
			g_print("Usage: bookmark rm NAME\n");
			*exit_code = 1;
			return TRUE;
		}

		name = g_ptr_array_index(argv, 2);
		if (g_hash_table_remove(self->bookmarks, name))
		{
			save_bookmarks(self);
			g_print("Removed bookmark '%s'\n", name);
			*exit_code = 0;
		}
		else
		{
			g_printerr("bookmark: '%s' not found\n", name);
			*exit_code = 1;
		}
		return TRUE;
	}

	g_print("Unknown subcommand: %s\n", subcmd);
	g_print("Usage: bookmark <add|go|list|rm> [name] [path]\n");
	*exit_code = 1;
	return TRUE;
}

static void
bacon_bookmarks_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_bookmarks_module_intercept_command;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

static GPtrArray *
bacon_bookmarks_module_complete(BaconCompletionProvider *provider,
                                const gchar            *line,
                                guint                   cursor_pos)
{
	BaconBookmarksModule *self = BACON_BOOKMARKS_MODULE(provider);
	GPtrArray     *results;
	GHashTableIter iter;
	gpointer       key, value;
	const gchar   *prefix;
	const gchar   *last_space;
	gsize          prefix_len;

	(void)cursor_pos;

	/* complete "bookmark" itself */
	if (g_str_has_prefix("bookmark", line) && !g_str_has_prefix(line, "bookmark"))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("bookmark"));
		return results;
	}

	/* complete subcommands for "bookmark <prefix>" */
	if (g_str_has_prefix(line, "bookmark ") &&
	    !g_str_has_prefix(line, "bookmark add ") &&
	    !g_str_has_prefix(line, "bookmark go ") &&
	    !g_str_has_prefix(line, "bookmark rm ") &&
	    !g_str_has_prefix(line, "bookmark list"))
	{
		static const gchar *subcmds[] = {
			"add", "go", "list", "rm", NULL
		};
		guint i;

		prefix = line + 9;  /* after "bookmark " */
		prefix_len = strlen(prefix);

		results = g_ptr_array_new_with_free_func(g_free);
		for (i = 0; subcmds[i] != NULL; i++)
		{
			if (prefix_len == 0 || g_str_has_prefix(subcmds[i], prefix))
				g_ptr_array_add(results, g_strdup(subcmds[i]));
		}

		if (results->len == 0)
		{
			g_ptr_array_unref(results);
			return NULL;
		}
		return results;
	}

	/* complete bookmark names for "bookmark go/rm <prefix>" */
	if (!g_str_has_prefix(line, "bookmark go ") &&
	    !g_str_has_prefix(line, "bookmark rm "))
		return NULL;

	last_space = strrchr(line, ' ');
	if (last_space == NULL)
		return NULL;
	prefix     = last_space + 1;
	prefix_len = strlen(prefix);

	results = g_ptr_array_new_with_free_func(g_free);

	g_hash_table_iter_init(&iter, self->bookmarks);
	while (g_hash_table_iter_next(&iter, &key, &value))
	{
		const gchar *name = (const gchar *)key;

		if (prefix_len == 0 || g_str_has_prefix(name, prefix))
			g_ptr_array_add(results, g_strdup(name));
	}

	if (results->len == 0)
	{
		g_ptr_array_unref(results);
		return NULL;
	}

	return results;
}

static void
bacon_bookmarks_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_bookmarks_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_bookmarks_module_finalize(GObject *object)
{
	BaconBookmarksModule *self = BACON_BOOKMARKS_MODULE(object);

	g_hash_table_destroy(self->bookmarks);
	g_free(self->bookmarks_path);

	G_OBJECT_CLASS(bacon_bookmarks_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_bookmarks_module_class_init(BaconBookmarksModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_bookmarks_module_finalize;

	module_class->activate        = bacon_bookmarks_module_activate;
	module_class->deactivate      = bacon_bookmarks_module_deactivate;
	module_class->get_name        = bacon_bookmarks_module_get_name;
	module_class->get_description = bacon_bookmarks_module_get_description;
}

static void
bacon_bookmarks_module_init(BaconBookmarksModule *self)
{
	self->shell          = NULL;
	self->bookmarks      = g_hash_table_new_full(g_str_hash, g_str_equal,
	                                              g_free, g_free);
	self->bookmarks_path = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_BOOKMARKS_MODULE;
}

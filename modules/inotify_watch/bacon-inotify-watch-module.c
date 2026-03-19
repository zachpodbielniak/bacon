/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-inotify-watch-module.c - File watcher builtin
 *
 * This module implements BaconCommandInterceptor to provide a
 * `watch` builtin that monitors a directory for changes and runs
 * a command when files are modified.  Uses GLib's GFileMonitor for
 * cross-platform file watching with a debounce timer.
 */

#define BACON_COMPILATION
#include "bacon-inotify-watch-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <gio/gio.h>
#include <string.h>

/* ── private types ─────────────────────────────────────────────────── */

typedef struct _WatchEntry WatchEntry;

struct _WatchEntry
{
	GFileMonitor *monitor;
	gchar        *dir_path;
	gchar        *command;
	guint         debounce_id;   /* GSource id for debounce timer */
};

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconInotifyWatchModule
{
	BaconModule  parent_instance;

	GPtrArray   *watchers;  /* owned array of WatchEntry* */
};

/* debounce delay in milliseconds */
#define DEBOUNCE_MS 100

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_inotify_watch_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_inotify_watch_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconInotifyWatchModule, bacon_inotify_watch_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          bacon_inotify_watch_module_command_interceptor_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_inotify_watch_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

static void
watch_entry_free(WatchEntry *entry)
{
	if (entry == NULL)
		return;

	if (entry->debounce_id > 0)
		g_source_remove(entry->debounce_id);

	if (entry->monitor != NULL)
	{
		g_file_monitor_cancel(entry->monitor);
		g_object_unref(entry->monitor);
	}

	g_free(entry->dir_path);
	g_free(entry->command);
	g_free(entry);
}

static gboolean
debounce_fire_cb(gpointer user_data)
{
	WatchEntry *entry = user_data;

	entry->debounce_id = 0;

	g_print("[watch] Change detected in %s, running: %s\n",
	        entry->dir_path, entry->command);

	g_spawn_command_line_async(entry->command, NULL);

	return G_SOURCE_REMOVE;
}

static void
on_file_changed(GFileMonitor      *monitor,
                GFile             *file,
                GFile             *other_file,
                GFileMonitorEvent  event_type,
                gpointer          user_data)
{
	WatchEntry *entry = user_data;

	(void)monitor;
	(void)file;
	(void)other_file;

	/* only trigger on meaningful changes */
	if (event_type != G_FILE_MONITOR_EVENT_CHANGED &&
	    event_type != G_FILE_MONITOR_EVENT_CREATED &&
	    event_type != G_FILE_MONITOR_EVENT_DELETED &&
	    event_type != G_FILE_MONITOR_EVENT_MOVED_IN &&
	    event_type != G_FILE_MONITOR_EVENT_MOVED_OUT)
		return;

	/* debounce: reset the timer on each event */
	if (entry->debounce_id > 0)
		g_source_remove(entry->debounce_id);

	entry->debounce_id = g_timeout_add(DEBOUNCE_MS, debounce_fire_cb, entry);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_inotify_watch_module_activate(BaconModule *module)
{
	BaconInotifyWatchModule *self = BACON_INOTIFY_WATCH_MODULE(module);

	self->watchers = g_ptr_array_new_with_free_func(
	    (GDestroyNotify)watch_entry_free);
	return TRUE;
}

static void
bacon_inotify_watch_module_deactivate(BaconModule *module)
{
	BaconInotifyWatchModule *self = BACON_INOTIFY_WATCH_MODULE(module);

	g_clear_pointer(&self->watchers, g_ptr_array_unref);
}

static const gchar *
bacon_inotify_watch_module_get_name(BaconModule *module)
{
	(void)module;
	return "inotify_watch";
}

static const gchar *
bacon_inotify_watch_module_get_description(BaconModule *module)
{
	(void)module;
	return "Watch directories for changes and run commands on modification";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_inotify_watch_module_intercept_command(BaconCommandInterceptor *self,
                                            gpointer                pipeline,
                                            gint                   *exit_code)
{
	BaconInotifyWatchModule *mod = BACON_INOTIFY_WATCH_MODULE(self);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "watch") != 0)
		return FALSE;

	/* watch --help / watch -h */
	if (argv->len >= 2)
	{
		const gchar *arg1 = g_ptr_array_index(argv, 1);

		if (strcmp(arg1, "--help") == 0 || strcmp(arg1, "-h") == 0)
		{
			g_print("watch - monitor directories for file changes\n"
			        "\n"
			        "Usage:\n"
			        "  watch DIR COMMAND       Watch DIR, run COMMAND on changes\n"
			        "  watch stop              Stop all active watchers\n"
			        "  watch --help            Show this help\n"
			        "\n"
			        "Examples:\n"
			        "  watch src \"make test\"\n"
			        "  watch . \"echo changed!\"\n"
			        "  watch /tmp/logs \"tail -1 /tmp/logs/*.log\"\n"
			        "  watch stop\n"
			        "\n"
			        "Changes are debounced at 100ms to avoid duplicate triggers.\n"
			        "Monitors are recursive within the specified directory.\n");
			*exit_code = 0;
			return TRUE;
		}
	}

	/* watch stop — cancel all watchers */
	if (argv->len >= 2)
	{
		const gchar *subcmd = g_ptr_array_index(argv, 1);

		if (strcmp(subcmd, "stop") == 0)
		{
			guint count;

			if (mod->watchers == NULL)
			{
				g_print("No active watchers.\n");
				*exit_code = 0;
				return TRUE;
			}

			count = mod->watchers->len;
			g_ptr_array_set_size(mod->watchers, 0);
			g_print("Stopped %u watcher(s).\n", count);
			*exit_code = 0;
			return TRUE;
		}
	}

	/* watch DIR COMMAND — set up a new watcher */
	if (argv->len >= 3)
	{
		const gchar *dir_path;
		GString *cmd_str;
		GFile *dir_file;
		GFileMonitor *monitor;
		GError *err = NULL;
		WatchEntry *entry;
		guint i;

		dir_path = g_ptr_array_index(argv, 1);

		/* build command from remaining args */
		cmd_str = g_string_new(NULL);
		for (i = 2; i < argv->len; i++)
		{
			if (i > 2)
				g_string_append_c(cmd_str, ' ');
			g_string_append(cmd_str, g_ptr_array_index(argv, i));
		}

		/* validate directory */
		if (!g_file_test(dir_path, G_FILE_TEST_IS_DIR))
		{
			g_printerr("watch: '%s' is not a directory\n", dir_path);
			g_string_free(cmd_str, TRUE);
			*exit_code = 1;
			return TRUE;
		}

		dir_file = g_file_new_for_path(dir_path);
		monitor = g_file_monitor_directory(dir_file,
		                                   G_FILE_MONITOR_NONE,
		                                   NULL, &err);
		g_object_unref(dir_file);

		if (monitor == NULL)
		{
			g_printerr("watch: failed to monitor '%s': %s\n",
			           dir_path, err->message);
			g_error_free(err);
			g_string_free(cmd_str, TRUE);
			*exit_code = 1;
			return TRUE;
		}

		entry = g_new0(WatchEntry, 1);
		entry->monitor  = monitor;
		entry->dir_path = g_strdup(dir_path);
		entry->command  = g_string_free(cmd_str, FALSE);
		entry->debounce_id = 0;

		g_signal_connect(monitor, "changed",
		                 G_CALLBACK(on_file_changed), entry);

		g_ptr_array_add(mod->watchers, entry);

		g_print("Watching '%s' for changes (run 'watch stop' to cancel)\n",
		        dir_path);
		*exit_code = 0;
		return TRUE;
	}

	/* usage */
	g_printerr("Usage: watch DIR COMMAND   - watch directory for changes\n"
	           "       watch stop          - stop all watchers\n");
	*exit_code = 1;
	return TRUE;
}

static void
bacon_inotify_watch_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_inotify_watch_module_intercept_command;
}

/* ── BaconCompletionProvider ───────────────────────────────────────── */

static GPtrArray *
bacon_inotify_watch_module_complete(BaconCompletionProvider *provider,
                                    const gchar             *line,
                                    guint                    cursor_pos)
{
	GPtrArray *results;
	const gchar *trimmed;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* skip leading whitespace */
	trimmed = line;
	while (*trimmed == ' ' || *trimmed == '\t')
		trimmed++;

	if (*trimmed == '\0')
		return NULL;

	/* complete the command name itself: "watc" -> "watch", etc. */
	if (g_str_has_prefix("watch", trimmed) && strchr(trimmed, ' ') == NULL)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("watch"));
		return results;
	}

	/* after "watch ", complete subcommands */
	if (g_str_has_prefix(trimmed, "watch "))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("stop"));
		return results;
	}

	return NULL;
}

static void
bacon_inotify_watch_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_inotify_watch_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_inotify_watch_module_finalize(GObject *object)
{
	BaconInotifyWatchModule *self = BACON_INOTIFY_WATCH_MODULE(object);

	g_clear_pointer(&self->watchers, g_ptr_array_unref);

	G_OBJECT_CLASS(bacon_inotify_watch_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_inotify_watch_module_class_init(BaconInotifyWatchModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_inotify_watch_module_finalize;

	module_class->activate        = bacon_inotify_watch_module_activate;
	module_class->deactivate      = bacon_inotify_watch_module_deactivate;
	module_class->get_name        = bacon_inotify_watch_module_get_name;
	module_class->get_description = bacon_inotify_watch_module_get_description;
}

static void
bacon_inotify_watch_module_init(BaconInotifyWatchModule *self)
{
	self->watchers = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_INOTIFY_WATCH_MODULE;
}

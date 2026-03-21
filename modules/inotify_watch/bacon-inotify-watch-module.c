/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-inotify-watch-module.c - Enhanced file watcher builtin
 *
 * This module implements BaconCommandInterceptor to provide a
 * `watch` builtin that monitors directories for changes and runs
 * commands when files are modified.  Uses GLib's GFileMonitor for
 * cross-platform file watching with a debounce timer.
 *
 * Features:
 *   - Glob pattern filtering (--pattern "*.c")
 *   - Recursive directory watching (--recursive)
 *   - Event type filtering (--event created|deleted|modified)
 *   - Per-watcher IDs with list/stop subcommands
 *   - Changed filename passed as $FILE (--exec)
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
	guint              id;            /* unique watcher ID */
	GFileMonitor      *monitor;      /* primary directory monitor */
	gchar             *dir_path;
	gchar             *command;
	gchar             *pattern;      /* glob pattern, or NULL for all */
	gboolean           recursive;
	gboolean           use_exec;     /* pass $FILE to command */
	guint              filter_mask;  /* bitmask of events to handle */
	guint              debounce_id;  /* GSource id for debounce timer */
	gchar             *pending_file; /* file path awaiting debounce fire */
	GPtrArray         *sub_monitors; /* (element-type GFileMonitor) for recursive */
};

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconInotifyWatchModule
{
	BaconModule  parent_instance;

	GPtrArray   *watchers;   /* owned array of WatchEntry* */
	guint        next_id;    /* monotonically increasing watcher ID */
};

/* debounce delay in milliseconds */
#define DEBOUNCE_MS 100

/* sentinel: accept all meaningful events */
#define FILTER_ALL  0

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
	guint i;

	if (entry == NULL)
		return;

	if (entry->debounce_id > 0)
		g_source_remove(entry->debounce_id);

	if (entry->monitor != NULL)
	{
		g_file_monitor_cancel(entry->monitor);
		g_object_unref(entry->monitor);
	}

	/* cancel and free recursive sub-monitors */
	if (entry->sub_monitors != NULL)
	{
		for (i = 0; i < entry->sub_monitors->len; i++)
		{
			GFileMonitor *sub = g_ptr_array_index(entry->sub_monitors, i);
			g_file_monitor_cancel(sub);
		}
		g_ptr_array_unref(entry->sub_monitors);
	}

	g_free(entry->dir_path);
	g_free(entry->command);
	g_free(entry->pattern);
	g_free(entry->pending_file);
	g_free(entry);
}

/*
 * event_matches_filter:
 *
 * Returns TRUE if the given event type passes the entry's filter.
 * A filter_mask of FILTER_ALL (0) accepts all meaningful events.
 */
static gboolean
event_matches_filter(WatchEntry *entry, GFileMonitorEvent event_type)
{
	if (entry->filter_mask == FILTER_ALL)
	{
		/* accept the standard meaningful set */
		return (event_type == G_FILE_MONITOR_EVENT_CHANGED  ||
		        event_type == G_FILE_MONITOR_EVENT_CREATED  ||
		        event_type == G_FILE_MONITOR_EVENT_DELETED  ||
		        event_type == G_FILE_MONITOR_EVENT_MOVED_IN ||
		        event_type == G_FILE_MONITOR_EVENT_MOVED_OUT);
	}

	/* filter_mask stores specific event types as bit flags.
	 * We pack event types as (1 << event_type). */
	return (entry->filter_mask & (1u << (guint)event_type)) != 0;
}

static gboolean
debounce_fire_cb(gpointer user_data)
{
	WatchEntry *entry = user_data;

	entry->debounce_id = 0;

	if (entry->use_exec && entry->pending_file != NULL)
	{
		gchar **base_envp;
		gchar *argv_arr[4];

		/* build environment with $FILE set */
		base_envp = g_get_environ();
		base_envp = g_environ_setenv(base_envp, "FILE",
		                             entry->pending_file, TRUE);

		g_print("[watch #%u] Change: %s, running: %s\n",
		        entry->id, entry->pending_file, entry->command);

		/* use g_spawn_async with custom envp so $FILE is available */
		argv_arr[0] = "/bin/sh";
		argv_arr[1] = "-c";
		argv_arr[2] = entry->command;
		argv_arr[3] = NULL;

		g_spawn_async(NULL, argv_arr, base_envp,
		              G_SPAWN_SEARCH_PATH,
		              NULL, NULL, NULL, NULL);

		g_strfreev(base_envp);
	}
	else
	{
		g_print("[watch #%u] Change detected in %s, running: %s\n",
		        entry->id, entry->dir_path, entry->command);

		g_spawn_command_line_async(entry->command, NULL);
	}

	g_clear_pointer(&entry->pending_file, g_free);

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
	gchar *basename;

	(void)monitor;
	(void)other_file;

	/* check event filter */
	if (!event_matches_filter(entry, event_type))
		return;

	/* check glob pattern if set */
	if (entry->pattern != NULL && file != NULL)
	{
		basename = g_file_get_basename(file);
		if (basename != NULL)
		{
			gboolean matches;

			matches = g_pattern_match_simple(entry->pattern, basename);
			g_free(basename);
			if (!matches)
				return;
		}
	}

	/* store the changed file path for --exec */
	if (entry->use_exec && file != NULL)
	{
		g_free(entry->pending_file);
		entry->pending_file = g_file_get_path(file);
	}

	/* debounce: reset the timer on each event */
	if (entry->debounce_id > 0)
		g_source_remove(entry->debounce_id);

	entry->debounce_id = g_timeout_add(DEBOUNCE_MS, debounce_fire_cb, entry);
}

/*
 * add_recursive_monitors:
 *
 * Walks the directory tree rooted at @dir and creates a GFileMonitor
 * for each subdirectory, appending them to entry->sub_monitors.
 * Each sub-monitor shares the same on_file_changed callback.
 */
static void
add_recursive_monitors(WatchEntry *entry, GFile *dir)
{
	GFileEnumerator *enumerator;
	GFileInfo *info;
	GError *err = NULL;

	enumerator = g_file_enumerate_children(dir,
	    G_FILE_ATTRIBUTE_STANDARD_NAME ","
	    G_FILE_ATTRIBUTE_STANDARD_TYPE,
	    G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
	    NULL, &err);

	if (enumerator == NULL)
	{
		if (err != NULL)
			g_error_free(err);
		return;
	}

	while ((info = g_file_enumerator_next_file(enumerator, NULL, NULL)) != NULL)
	{
		if (g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY)
		{
			const gchar *name;
			GFile *child;
			GFileMonitor *sub_mon;

			name = g_file_info_get_name(info);
			child = g_file_get_child(dir, name);

			sub_mon = g_file_monitor_directory(child,
			    G_FILE_MONITOR_NONE, NULL, NULL);

			if (sub_mon != NULL)
			{
				g_signal_connect(sub_mon, "changed",
				                 G_CALLBACK(on_file_changed), entry);
				g_ptr_array_add(entry->sub_monitors, sub_mon);

				/* recurse into this subdirectory */
				add_recursive_monitors(entry, child);
			}

			g_object_unref(child);
		}
		g_object_unref(info);
	}

	g_object_unref(enumerator);
}

/*
 * parse_event_filter:
 *
 * Parses an event filter string like "created", "deleted", "modified",
 * or a comma/pipe separated combination.  Returns a bitmask, or
 * FILTER_ALL (0) on error.
 */
static guint
parse_event_filter(const gchar *filter_str)
{
	guint mask = 0;
	gchar **parts;
	gchar **iter;

	/* split on comma, pipe, or plus */
	parts = g_strsplit_set(filter_str, ",|+", -1);

	for (iter = parts; *iter != NULL; iter++)
	{
		gchar *s;

		s = g_strstrip(*iter);

		if (g_ascii_strcasecmp(s, "created") == 0)
		{
			mask |= (1u << (guint)G_FILE_MONITOR_EVENT_CREATED);
			mask |= (1u << (guint)G_FILE_MONITOR_EVENT_MOVED_IN);
		}
		else if (g_ascii_strcasecmp(s, "deleted") == 0)
		{
			mask |= (1u << (guint)G_FILE_MONITOR_EVENT_DELETED);
			mask |= (1u << (guint)G_FILE_MONITOR_EVENT_MOVED_OUT);
		}
		else if (g_ascii_strcasecmp(s, "modified") == 0 ||
		         g_ascii_strcasecmp(s, "changed") == 0)
		{
			mask |= (1u << (guint)G_FILE_MONITOR_EVENT_CHANGED);
		}
		else
		{
			g_printerr("watch: unknown event type '%s'\n", s);
			g_strfreev(parts);
			return FILTER_ALL;
		}
	}

	g_strfreev(parts);
	return mask;
}

/*
 * remove_entry_by_id:
 *
 * Removes and frees the WatchEntry with the given ID.
 * Returns TRUE if found and removed.
 */
static gboolean
remove_entry_by_id(BaconInotifyWatchModule *mod, guint id)
{
	guint i;

	if (mod->watchers == NULL)
		return FALSE;

	for (i = 0; i < mod->watchers->len; i++)
	{
		WatchEntry *entry = g_ptr_array_index(mod->watchers, i);
		if (entry->id == id)
		{
			g_ptr_array_remove_index(mod->watchers, i);
			return TRUE;
		}
	}

	return FALSE;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_inotify_watch_module_activate(BaconModule *module)
{
	BaconInotifyWatchModule *self = BACON_INOTIFY_WATCH_MODULE(module);

	self->watchers = g_ptr_array_new_with_free_func(
	    (GDestroyNotify)watch_entry_free);
	self->next_id = 1;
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

static void
print_help(void)
{
	g_print(
	    "watch - monitor directories for file changes\n"
	    "\n"
	    "Usage:\n"
	    "  watch [OPTIONS] DIR COMMAND\n"
	    "  watch list                    List active watchers\n"
	    "  watch stop [ID]               Stop watcher by ID (or all)\n"
	    "  watch --help                  Show this help\n"
	    "\n"
	    "Options:\n"
	    "  --pattern GLOB    Only trigger on files matching the glob\n"
	    "                    (e.g., --pattern \"*.c\")\n"
	    "  --recursive       Watch subdirectories recursively\n"
	    "  --event TYPE      Filter by event type: created, deleted,\n"
	    "                    modified (comma-separated for multiple)\n"
	    "  --exec            Pass changed filename as $FILE to command\n"
	    "\n"
	    "Examples:\n"
	    "  watch src \"make test\"\n"
	    "  watch --pattern \"*.c\" --recursive src \"make\"\n"
	    "  watch --event created /tmp/incoming \"process.sh\"\n"
	    "  watch --exec --pattern \"*.log\" /var/log \"echo $FILE changed\"\n"
	    "  watch list\n"
	    "  watch stop 3\n"
	    "  watch stop\n"
	    "\n"
	    "Changes are debounced at 100ms to avoid duplicate triggers.\n");
}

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
	guint argc;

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

	argc = argv->len;

	/* watch (no args) */
	if (argc < 2)
	{
		g_printerr("Usage: watch [OPTIONS] DIR COMMAND\n"
		           "       watch list | watch stop [ID]\n"
		           "Try 'watch --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	/* watch --help / watch -h */
	{
		const gchar *arg1 = g_ptr_array_index(argv, 1);

		if (strcmp(arg1, "--help") == 0 || strcmp(arg1, "-h") == 0)
		{
			print_help();
			*exit_code = 0;
			return TRUE;
		}

		/* watch list — show active watchers */
		if (strcmp(arg1, "list") == 0)
		{
			guint i;

			if (mod->watchers == NULL || mod->watchers->len == 0)
			{
				g_print("No active watchers.\n");
				*exit_code = 0;
				return TRUE;
			}

			g_print("%-4s  %-30s  %-15s  %s\n",
			        "ID", "Directory", "Pattern", "Command");
			g_print("%-4s  %-30s  %-15s  %s\n",
			        "----", "------------------------------",
			        "---------------", "-------");

			for (i = 0; i < mod->watchers->len; i++)
			{
				WatchEntry *entry = g_ptr_array_index(mod->watchers, i);

				g_print("%-4u  %-30s  %-15s  %s%s%s\n",
				        entry->id,
				        entry->dir_path,
				        entry->pattern ? entry->pattern : "*",
				        entry->recursive ? "[R] " : "",
				        entry->use_exec ? "[E] " : "",
				        entry->command);
			}

			*exit_code = 0;
			return TRUE;
		}

		/* watch stop [ID] — cancel specific or all watchers */
		if (strcmp(arg1, "stop") == 0)
		{
			if (mod->watchers == NULL || mod->watchers->len == 0)
			{
				g_print("No active watchers.\n");
				*exit_code = 0;
				return TRUE;
			}

			if (argc >= 3)
			{
				/* stop a specific watcher by ID */
				const gchar *id_str;
				guint id;
				gchar *endptr;

				id_str = g_ptr_array_index(argv, 2);
				id = (guint)g_ascii_strtoull(id_str, &endptr, 10);

				if (*endptr != '\0' || id == 0)
				{
					g_printerr("watch: invalid watcher ID '%s'\n",
					           id_str);
					*exit_code = 1;
					return TRUE;
				}

				if (remove_entry_by_id(mod, id))
				{
					g_print("Stopped watcher #%u.\n", id);
					*exit_code = 0;
				}
				else
				{
					g_printerr("watch: no watcher with ID %u\n", id);
					*exit_code = 1;
				}
				return TRUE;
			}
			else
			{
				/* stop all */
				guint count;

				count = mod->watchers->len;
				g_ptr_array_set_size(mod->watchers, 0);
				g_print("Stopped %u watcher(s).\n", count);
				*exit_code = 0;
				return TRUE;
			}
		}
	}

	/* watch [OPTIONS] DIR COMMAND — parse flags and set up watcher */
	{
		const gchar *dir_path = NULL;
		GString *cmd_str;
		gchar *pattern = NULL;
		gboolean recursive = FALSE;
		gboolean use_exec = FALSE;
		guint filter_mask = FILTER_ALL;
		guint i;
		gboolean parsing_flags;
		GFile *dir_file;
		GFileMonitor *monitor;
		GError *err = NULL;
		WatchEntry *entry;

		/* parse optional flags, then positional DIR and COMMAND */
		i = 1;
		parsing_flags = TRUE;

		while (i < argc && parsing_flags)
		{
			const gchar *arg = g_ptr_array_index(argv, i);

			if (strcmp(arg, "--pattern") == 0)
			{
				i++;
				if (i >= argc)
				{
					g_printerr("watch: --pattern requires an argument\n");
					g_free(pattern);
					*exit_code = 1;
					return TRUE;
				}
				g_free(pattern);
				pattern = g_strdup(g_ptr_array_index(argv, i));
				i++;
			}
			else if (strcmp(arg, "--recursive") == 0 ||
			         strcmp(arg, "-r") == 0)
			{
				recursive = TRUE;
				i++;
			}
			else if (strcmp(arg, "--event") == 0)
			{
				i++;
				if (i >= argc)
				{
					g_printerr("watch: --event requires an argument\n");
					g_free(pattern);
					*exit_code = 1;
					return TRUE;
				}
				filter_mask = parse_event_filter(
				    g_ptr_array_index(argv, i));
				i++;
			}
			else if (strcmp(arg, "--exec") == 0)
			{
				use_exec = TRUE;
				i++;
			}
			else if (arg[0] == '-' && arg[1] == '-')
			{
				g_printerr("watch: unknown option '%s'\n", arg);
				g_free(pattern);
				*exit_code = 1;
				return TRUE;
			}
			else
			{
				/* first non-flag is DIR */
				parsing_flags = FALSE;
			}
		}

		/* we need at least DIR and COMMAND remaining */
		if (i + 1 >= argc)
		{
			g_printerr("Usage: watch [OPTIONS] DIR COMMAND\n");
			g_free(pattern);
			*exit_code = 1;
			return TRUE;
		}

		dir_path = g_ptr_array_index(argv, i);
		i++;

		/* build command from remaining args */
		cmd_str = g_string_new(NULL);
		for (; i < argc; i++)
		{
			if (cmd_str->len > 0)
				g_string_append_c(cmd_str, ' ');
			g_string_append(cmd_str, g_ptr_array_index(argv, i));
		}

		/* validate directory */
		if (!g_file_test(dir_path, G_FILE_TEST_IS_DIR))
		{
			g_printerr("watch: '%s' is not a directory\n", dir_path);
			g_string_free(cmd_str, TRUE);
			g_free(pattern);
			*exit_code = 1;
			return TRUE;
		}

		dir_file = g_file_new_for_path(dir_path);
		monitor = g_file_monitor_directory(dir_file,
		                                   G_FILE_MONITOR_NONE,
		                                   NULL, &err);

		if (monitor == NULL)
		{
			g_printerr("watch: failed to monitor '%s': %s\n",
			           dir_path, err->message);
			g_error_free(err);
			g_object_unref(dir_file);
			g_string_free(cmd_str, TRUE);
			g_free(pattern);
			*exit_code = 1;
			return TRUE;
		}

		entry = g_new0(WatchEntry, 1);
		entry->id           = mod->next_id++;
		entry->monitor      = monitor;
		entry->dir_path     = g_strdup(dir_path);
		entry->command      = g_string_free(cmd_str, FALSE);
		entry->pattern      = pattern;
		entry->recursive    = recursive;
		entry->use_exec     = use_exec;
		entry->filter_mask  = filter_mask;
		entry->debounce_id  = 0;
		entry->pending_file = NULL;
		entry->sub_monitors = g_ptr_array_new_with_free_func(
		    (GDestroyNotify)g_object_unref);

		g_signal_connect(monitor, "changed",
		                 G_CALLBACK(on_file_changed), entry);

		/* set up recursive sub-monitors */
		if (recursive)
			add_recursive_monitors(entry, dir_file);

		g_object_unref(dir_file);

		g_ptr_array_add(mod->watchers, entry);

		if (pattern != NULL)
		{
			g_print("Watching '%s'%s [pattern: %s] "
			        "(watcher #%u, 'watch stop %u' to cancel)\n",
			        dir_path,
			        recursive ? " [recursive]" : "",
			        pattern,
			        entry->id, entry->id);
		}
		else
		{
			g_print("Watching '%s'%s "
			        "(watcher #%u, 'watch stop %u' to cancel)\n",
			        dir_path,
			        recursive ? " [recursive]" : "",
			        entry->id, entry->id);
		}

		*exit_code = 0;
		return TRUE;
	}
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
	const gchar *after_watch;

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

	/* after "watch ", complete subcommands and flags */
	if (g_str_has_prefix(trimmed, "watch "))
	{
		after_watch = trimmed + 6;

		/* skip whitespace after "watch " */
		while (*after_watch == ' ' || *after_watch == '\t')
			after_watch++;

		results = g_ptr_array_new_with_free_func(g_free);

		/* if the user is typing a flag (starts with -) */
		if (*after_watch == '-' || *after_watch == '\0')
		{
			g_ptr_array_add(results, g_strdup("stop"));
			g_ptr_array_add(results, g_strdup("list"));
			g_ptr_array_add(results, g_strdup("--pattern"));
			g_ptr_array_add(results, g_strdup("--recursive"));
			g_ptr_array_add(results, g_strdup("--event"));
			g_ptr_array_add(results, g_strdup("--exec"));
			g_ptr_array_add(results, g_strdup("--help"));
		}
		else
		{
			/* offer subcommands */
			g_ptr_array_add(results, g_strdup("stop"));
			g_ptr_array_add(results, g_strdup("list"));
		}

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
	self->next_id  = 1;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_INOTIFY_WATCH_MODULE;
}

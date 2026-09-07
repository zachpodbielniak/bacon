/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-notify-module.c - Desktop notification for long commands
 *
 * This module extends BaconModule and implements:
 *   - BaconPipelineObserver:  records start time and notifies on completion
 *   - BaconJobHook:           notifies when background jobs finish
 *
 * Notifications are opt-in via bacon's config file, with a configurable
 * minimum duration (30 seconds by default) for commands and background jobs.
 */

#define BACON_COMPILATION
#include "bacon-notify-module.h"
#include <interfaces/bacon-pipeline-observer.h>
#include <interfaces/bacon-job-hook.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <core/bacon-job-manager.h>
#include <core/bacon-config.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <errno.h>
#include <string.h>

/* ── threshold in seconds ──────────────────────────────────────────── */

#define NOTIFY_THRESHOLD_SECS 30

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconNotifyModule
{
	BaconModule  parent_instance;
	gboolean     notify_enabled;
	gint64       notify_threshold_seconds;

	/* maps job pointer -> gint64 start time (monotonic usec) */
	GHashTable  *job_start_times;

	/* maps pipeline pointer -> gint64 start time (monotonic usec) */
	GHashTable  *start_times;

	/* the command text for the current pipeline */
	GHashTable  *commands;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_notify_module_pipeline_observer_init(BaconPipelineObserverInterface *iface);
static void bacon_notify_module_job_hook_init         (BaconJobHookInterface          *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconNotifyModule, bacon_notify_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_PIPELINE_OBSERVER,
	                      bacon_notify_module_pipeline_observer_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_JOB_HOOK,
	                      bacon_notify_module_job_hook_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * send_notification:
 *
 * Sends a desktop notification via notify-send.
 */
static void
send_notification(const gchar *title, const gchar *body)
{
	gchar *cmdline;
	gchar *escaped_title;
	gchar *escaped_body;

	escaped_title = g_shell_quote(title);
	escaped_body  = g_shell_quote(body);

	cmdline = g_strdup_printf("notify-send %s %s", escaped_title, escaped_body);

	g_spawn_command_line_async(cmdline, NULL);

	g_free(cmdline);
	g_free(escaped_title);
	g_free(escaped_body);
}

/*
 * format_duration:
 *
 * Formats a duration in seconds to a human-readable string.
 */
static gchar *
format_duration(gint64 seconds)
{
	if (seconds < 60)
		return g_strdup_printf("%" G_GINT64_FORMAT "s", seconds);

	if (seconds < 3600)
		return g_strdup_printf("%" G_GINT64_FORMAT "m %" G_GINT64_FORMAT "s",
		                       seconds / 60, seconds % 60);

	return g_strdup_printf("%" G_GINT64_FORMAT "h %" G_GINT64_FORMAT "m",
	                       seconds / 3600, (seconds % 3600) / 60);
}

/*
 * get_pipeline_command:
 *
 * Extracts the command name from the first stage of a pipeline.
 */
static gchar *
get_pipeline_command(gpointer pipeline)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	GString *cmd;
	guint i;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return g_strdup("(unknown)");

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return g_strdup("(unknown)");

	cmd = g_string_new(NULL);
	for (i = 0; i < argv->len; i++)
	{
		if (i > 0)
			g_string_append_c(cmd, ' ');
		g_string_append(cmd, (const gchar *)g_ptr_array_index(argv, i));
	}

	return g_string_free(cmd, FALSE);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_notify_module_activate(BaconModule *module)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(module);
	g_autoptr(BaconConfig) config = bacon_config_new();
	g_autoptr(GError) error = NULL;
	g_autofree gchar *path = NULL;
	const gchar *value;
	gchar *end;
	gint64 seconds;

	/* Reload on activation; a missing or unreadable config stays opt-out. */
	self->notify_enabled = FALSE;
	self->notify_threshold_seconds = NOTIFY_THRESHOLD_SECS;
	g_hash_table_remove_all(self->start_times);
	g_hash_table_remove_all(self->commands);
	g_hash_table_remove_all(self->job_start_times);
	path = g_build_filename(g_get_user_config_dir(), "bacon", "config", NULL);
	if (!bacon_config_load(config, path, &error))
	{
		g_printerr("notify: cannot load %s: %s; notifications disabled\n",
		           path, error->message);
		return TRUE;
	}

	value = bacon_config_get_string(config, "notify_enabled");
	if (value != NULL)
	{
		if (g_ascii_strcasecmp(value, "true") == 0 ||
		    g_ascii_strcasecmp(value, "yes") == 0 || strcmp(value, "1") == 0)
			self->notify_enabled = TRUE;
		else if (g_ascii_strcasecmp(value, "false") != 0 &&
		         g_ascii_strcasecmp(value, "no") != 0 && strcmp(value, "0") != 0)
			g_printerr("notify: invalid notify_enabled '%s'; using false\n", value);
	}

	/* Require decimal digits only, checking overflow before accepting seconds. */
	value = bacon_config_get_string(config, "notify_threshold_seconds");
	if (value != NULL)
	{
		errno = 0;
		seconds = g_ascii_strtoll(value, &end, 10);
		if (*value == '\0' || strspn(value, "0123456789") != strlen(value) ||
		    *end != '\0' || errno == ERANGE || seconds < 0)
			g_printerr("notify: invalid notify_threshold_seconds '%s'; using %d\n",
			           value, NOTIFY_THRESHOLD_SECS);
		else
			self->notify_threshold_seconds = seconds;
	}
	return TRUE;
}

static void
bacon_notify_module_deactivate(BaconModule *module)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(module);

	g_hash_table_remove_all(self->start_times);
	g_hash_table_remove_all(self->commands);
	g_hash_table_remove_all(self->job_start_times);
	self->notify_enabled = FALSE;
}

static const gchar *
bacon_notify_module_get_name(BaconModule *module)
{
	(void)module;
	return "notify";
}

static const gchar *
bacon_notify_module_get_description(BaconModule *module)
{
	(void)module;
	return "Desktop notification for long-running commands";
}

/* ── BaconPipelineObserver ──────────────────────────────────────────── */

static void
bacon_notify_module_on_stage_started(BaconPipelineObserver *observer,
                                     gpointer              pipeline,
                                     guint                 stage_index)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(observer);
	gint64 *start_time;
	gchar  *cmd;

	/* only track the first stage (index 0) for timing */
	if (!self->notify_enabled || stage_index != 0)
		return;

	start_time  = g_new(gint64, 1);
	*start_time = g_get_monotonic_time();

	g_hash_table_insert(self->start_times, pipeline, start_time);

	cmd = get_pipeline_command(pipeline);
	g_hash_table_insert(self->commands, pipeline, cmd);
}

static void
bacon_notify_module_on_stage_completed(BaconPipelineObserver *observer,
                                       gpointer              pipeline,
                                       guint                 stage_index,
                                       gint                  exit_code)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(observer);
	gint64 *start_time;
	gchar  *cmd;
	gint64  elapsed_usec;
	gint64  elapsed_sec;
	gchar  *duration_str;
	gchar  *title;
	gchar  *body;

	(void)stage_index;

	start_time = g_hash_table_lookup(self->start_times, pipeline);
	if (start_time == NULL)
		return;

	elapsed_usec = g_get_monotonic_time() - *start_time;
	elapsed_sec  = elapsed_usec / G_USEC_PER_SEC;

	if (!self->notify_enabled || elapsed_sec < self->notify_threshold_seconds)
	{
		g_hash_table_remove(self->start_times, pipeline);
		g_hash_table_remove(self->commands, pipeline);
		return;
	}

	cmd = g_hash_table_lookup(self->commands, pipeline);
	if (cmd == NULL)
		cmd = "(unknown)";

	duration_str = format_duration(elapsed_sec);

	if (exit_code == 0)
		title = g_strdup_printf("Command completed");
	else
		title = g_strdup_printf("Command failed (exit %d)", exit_code);

	body = g_strdup_printf("%s finished in %s", cmd, duration_str);

	send_notification(title, body);

	g_free(title);
	g_free(body);
	g_free(duration_str);

	g_hash_table_remove(self->start_times, pipeline);
	g_hash_table_remove(self->commands, pipeline);
}

static void
bacon_notify_module_pipeline_observer_init(BaconPipelineObserverInterface *iface)
{
	iface->on_stage_started   = bacon_notify_module_on_stage_started;
	iface->on_stage_completed = bacon_notify_module_on_stage_completed;
}

/* ── BaconJobHook ──────────────────────────────────────────────────── */

static void
bacon_notify_module_on_job_started(BaconJobHook *hook,
                                   gpointer     job)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(hook);
	gint64 *start_time;

	/* Keep job timing independent from foreground pipeline timing. */
	if (!self->notify_enabled)
		return;
	start_time = g_new(gint64, 1);
	*start_time = g_get_monotonic_time();
	g_hash_table_insert(self->job_start_times, job, start_time);
}

static void
bacon_notify_module_on_job_finished(BaconJobHook *hook,
                                    gpointer     job,
                                    gint         exit_code)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(hook);
	BaconJob *bj = (BaconJob *)job;
	gint64 *start_time;
	gint64 elapsed_sec;
	gchar *title;
	gchar *body;

	/* Consume timing even for short jobs, preventing duplicate notifications. */
	start_time = g_hash_table_lookup(self->job_start_times, job);
	if (start_time == NULL)
		return;
	elapsed_sec = (g_get_monotonic_time() - *start_time) / G_USEC_PER_SEC;
	g_hash_table_remove(self->job_start_times, job);
	if (!self->notify_enabled || elapsed_sec < self->notify_threshold_seconds)
		return;

	if (exit_code == 0)
		title = g_strdup("Background job completed");
	else
		title = g_strdup_printf("Background job failed (exit %d)", exit_code);

	body = g_strdup_printf("[%u] %s", bj->id,
	                       bj->command ? bj->command : "(unknown)");

	send_notification(title, body);

	g_free(title);
	g_free(body);
}

static void
bacon_notify_module_on_job_stopped(BaconJobHook *hook,
                                   gpointer     job)
{
	(void)hook;
	(void)job;
	/* no notification for stopped jobs */
}

static void
bacon_notify_module_job_hook_init(BaconJobHookInterface *iface)
{
	iface->on_job_started  = bacon_notify_module_on_job_started;
	iface->on_job_finished = bacon_notify_module_on_job_finished;
	iface->on_job_stopped  = bacon_notify_module_on_job_stopped;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_notify_module_finalize(GObject *object)
{
	BaconNotifyModule *self = BACON_NOTIFY_MODULE(object);

	g_hash_table_destroy(self->start_times);
	g_hash_table_destroy(self->commands);
	g_hash_table_destroy(self->job_start_times);

	G_OBJECT_CLASS(bacon_notify_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_notify_module_class_init(BaconNotifyModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_notify_module_finalize;

	module_class->activate        = bacon_notify_module_activate;
	module_class->deactivate      = bacon_notify_module_deactivate;
	module_class->get_name        = bacon_notify_module_get_name;
	module_class->get_description = bacon_notify_module_get_description;
}

static void
bacon_notify_module_init(BaconNotifyModule *self)
{
	self->notify_enabled = FALSE;
	self->notify_threshold_seconds = NOTIFY_THRESHOLD_SECS;
	self->job_start_times = g_hash_table_new_full(g_direct_hash, g_direct_equal,
	                                            NULL, g_free);
	self->start_times = g_hash_table_new_full(g_direct_hash, g_direct_equal,
	                                          NULL, g_free);
	self->commands    = g_hash_table_new_full(g_direct_hash, g_direct_equal,
	                                          NULL, g_free);
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_NOTIFY_MODULE;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <glib/gstdio.h>

static gint64 test_time;
static gchar *test_config_dir;
static GPtrArray *test_spawns;
static GString *test_errors;

/* Replace only the included module's clock, config path and spawn boundary. */
static gint64
test_monotonic_time(void)
{
	return test_time;
}

static const gchar *
test_user_config_dir(void)
{
	g_assert_nonnull(test_config_dir);
	return test_config_dir;
}

static gboolean
test_spawn(const gchar *command_line, GError **error)
{
	(void)error;
	g_ptr_array_add(test_spawns, g_strdup(command_line));
	return TRUE;
}

#define g_get_monotonic_time test_monotonic_time
#define g_get_user_config_dir test_user_config_dir
#define g_spawn_command_line_async test_spawn
#define bacon_module_register test_notify_register
#include "../modules/notify/bacon-notify-module.c"
#undef bacon_module_register
#undef g_spawn_command_line_async
#undef g_get_user_config_dir
#undef g_get_monotonic_time

typedef struct
{
	BaconModule *module;
	BaconPipeline *pipeline;
	BaconJob job;
	gchar *directory;
	gchar *config;
	GPrintFunc old_printerr;
} NotifyFixture;

/* g_printerr diagnostics are not GLog messages; preserve their actual text. */
static void
capture_printerr(const gchar *message)
{
	g_string_append(test_errors, message);
}

/* No shell is created and every config load receives this temporary path. */
static void
notify_setup(NotifyFixture *fixture, gconstpointer data)
{
	g_autoptr(GError) error = NULL;

	(void)data;
	test_time = G_USEC_PER_SEC;
	test_config_dir = g_dir_make_tmp("bacon-notify-XXXXXX", &error);
	g_assert_no_error(error);
	fixture->directory = g_build_filename(test_config_dir, "bacon", NULL);
	fixture->config = g_build_filename(fixture->directory, "config", NULL);
	g_assert_cmpint(g_mkdir(fixture->directory, 0700), ==, 0);
	test_spawns = g_ptr_array_new_with_free_func(g_free);
	test_errors = g_string_new(NULL);
	fixture->old_printerr = g_set_printerr_handler(capture_printerr);
	fixture->module = g_object_new(test_notify_register(), NULL);
	fixture->pipeline = bacon_pipeline_new();
	fixture->job.id = 7;
	fixture->job.command = g_strdup("echo 'background'");
}

/* Remove only fixture-owned files and restore the process diagnostic handler. */
static void
notify_teardown(NotifyFixture *fixture, gconstpointer data)
{
	(void)data;
	bacon_module_deactivate(fixture->module);
	g_object_unref(fixture->module);
	g_object_unref(fixture->pipeline);
	g_free(fixture->job.command);
	g_set_printerr_handler(fixture->old_printerr);
	g_string_free(test_errors, TRUE);
	g_ptr_array_unref(test_spawns);
	if (g_file_test(fixture->config, G_FILE_TEST_EXISTS))
		g_assert_cmpint(g_remove(fixture->config), ==, 0);
	g_assert_cmpint(g_rmdir(fixture->directory), ==, 0);
	g_assert_cmpint(g_rmdir(test_config_dir), ==, 0);
	g_free(fixture->config);
	g_free(fixture->directory);
	g_clear_pointer(&test_config_dir, g_free);
}

/* Activate through the public lifecycle after writing a real KEY=VALUE file. */
static void
activate_config(NotifyFixture *fixture, const gchar *contents)
{
	g_autoptr(GError) error = NULL;

	bacon_module_deactivate(fixture->module);
	g_string_truncate(test_errors, 0);
	if (contents != NULL)
	{
		g_assert_true(g_file_set_contents(fixture->config, contents, -1, &error));
		g_assert_no_error(error);
	}
	else if (g_file_test(fixture->config, G_FILE_TEST_EXISTS))
		g_assert_cmpint(g_remove(fixture->config), ==, 0);
	g_assert_true(bacon_module_activate(fixture->module));
}

/* Check observable argv, including quoting, rather than only private settings. */
static void
assert_notification(guint index, const gchar *title, const gchar *body)
{
	g_auto(GStrv) argv = NULL;
	g_autoptr(GError) error = NULL;
	gint argc;

	g_assert_true(g_shell_parse_argv((const gchar *)g_ptr_array_index(test_spawns, index),
		&argc, &argv, &error));
	g_assert_no_error(error);
	g_assert_cmpint(argc, ==, 3);
	g_assert_cmpstr(argv[0], ==, "notify-send");
	g_assert_cmpstr(argv[1], ==, title);
	g_assert_cmpstr(argv[2], ==, body);
}

/* Exercise both timing paths, consuming even short runs and duplicate completions. */
static void
check_duration(NotifyFixture *fixture, gint64 elapsed, gboolean expected)
{
	BaconPipelineObserver *observer = BACON_PIPELINE_OBSERVER(fixture->module);
	BaconJobHook *hook = BACON_JOB_HOOK(fixture->module);
	BaconNotifyModule *module = BACON_NOTIFY_MODULE(fixture->module);
	g_autofree gchar *body = NULL;

	g_ptr_array_set_size(test_spawns, 0);
	bacon_notify_module_on_stage_started(observer, fixture->pipeline, 0);
	bacon_notify_module_on_job_started(hook, &fixture->job);
	test_time += elapsed;
	/* Starting a later stage must not reset the first stage's timer. */
	bacon_notify_module_on_stage_started(observer, fixture->pipeline, 1);
	bacon_notify_module_on_stage_completed(observer, fixture->pipeline, 0, 0);
	g_assert_cmpuint(test_spawns->len, ==, expected ? 1 : 0);
	bacon_notify_module_on_job_finished(hook, &fixture->job, 2);
	g_assert_cmpuint(test_spawns->len, ==, expected ? 2 : 0);
	if (expected)
	{
		body = g_strdup_printf("(unknown) finished in %" G_GINT64_FORMAT "s",
			elapsed / G_USEC_PER_SEC);
		assert_notification(0, "Command completed", body);
		assert_notification(1, "Background job failed (exit 2)", "[7] echo 'background'");
	}
	/* A much later duplicate must not resurrect a below-threshold completion. */
	test_time += 120 * G_USEC_PER_SEC;
	bacon_notify_module_on_stage_completed(observer, fixture->pipeline, 1, 1);
	bacon_notify_module_on_job_finished(hook, &fixture->job, 0);
	g_assert_cmpuint(test_spawns->len, ==, expected ? 2 : 0);
	g_assert_cmpuint(g_hash_table_size(module->start_times), ==, 0);
	g_assert_cmpuint(g_hash_table_size(module->commands), ==, 0);
	g_assert_cmpuint(g_hash_table_size(module->job_start_times), ==, 0);
}

/* Keep defaults, validation and microsecond boundary cases in one small table. */
static void
test_notify_config(NotifyFixture *fixture, gconstpointer data)
{
	static const struct
	{
		const gchar *config;
		gboolean enabled;
		gint64 threshold;
		const gchar *invalid;
	} cases[] = {
		{ NULL, FALSE, 30, NULL },
		{ "# No notify settings\n", FALSE, 30, NULL },
		{ "notify_enabled=false\nnotify_threshold_seconds=0\n", FALSE, 0, NULL },
		{ "notify_enabled=true\n", TRUE, 30, NULL },
		{ "notify_enabled=true\nnotify_threshold_seconds=7\n", TRUE, 7, NULL },
		{ "notify_enabled=true\nnotify_threshold_seconds=0\n", TRUE, 0, NULL },
		{ "notify_enabled=true\nnotify_threshold_seconds=-1\n", TRUE, 30, "-1" },
		{ "notify_enabled=true\nnotify_threshold_seconds=abc\n", TRUE, 30, "abc" },
		{ "notify_enabled=true\nnotify_threshold_seconds=9223372036854775808\n",
			TRUE, 30, "9223372036854775808" }
	};
	guint i;

	(void)data;
	for (i = 0; i < G_N_ELEMENTS(cases); i++)
	{
		g_autofree gchar *diagnostic = NULL;

		g_test_message("config case %u", i);
		activate_config(fixture, cases[i].config);
		if (cases[i].invalid != NULL)
			diagnostic = g_strdup_printf(
				"notify: invalid notify_threshold_seconds '%s'; using 30\n", cases[i].invalid);
		g_assert_cmpstr(test_errors->str, ==, diagnostic != NULL ? diagnostic : "");
		if (cases[i].threshold > 0)
			check_duration(fixture, cases[i].threshold * G_USEC_PER_SEC - 1, FALSE);
		check_duration(fixture, cases[i].threshold * G_USEC_PER_SEC, cases[i].enabled);
		check_duration(fixture, (cases[i].threshold + 1) * G_USEC_PER_SEC, cases[i].enabled);
	}
}

/* Deactivation discards all pending work; reactivation reloads config and defaults. */
static void
test_notify_lifecycle(NotifyFixture *fixture, gconstpointer data)
{
	BaconNotifyModule *module = BACON_NOTIFY_MODULE(fixture->module);
	BaconPipelineObserver *observer = BACON_PIPELINE_OBSERVER(fixture->module);
	BaconJobHook *hook = BACON_JOB_HOOK(fixture->module);

	(void)data;
	activate_config(fixture, "notify_enabled=true\nnotify_threshold_seconds=0\n");
	/* Completion without a matching start is harmless even at threshold zero. */
	bacon_notify_module_on_stage_completed(observer, fixture->pipeline, 0, 0);
	bacon_notify_module_on_job_finished(hook, &fixture->job, 0);
	g_assert_cmpuint(test_spawns->len, ==, 0);
	bacon_notify_module_on_stage_started(observer, fixture->pipeline, 0);
	bacon_notify_module_on_job_started(hook, &fixture->job);
	g_assert_cmpuint(g_hash_table_size(module->start_times), ==, 1);
	g_assert_cmpuint(g_hash_table_size(module->commands), ==, 1);
	g_assert_cmpuint(g_hash_table_size(module->job_start_times), ==, 1);
	bacon_module_deactivate(fixture->module);
	g_assert_cmpuint(g_hash_table_size(module->start_times), ==, 0);
	g_assert_cmpuint(g_hash_table_size(module->commands), ==, 0);
	g_assert_cmpuint(g_hash_table_size(module->job_start_times), ==, 0);
	check_duration(fixture, 31 * G_USEC_PER_SEC, FALSE);
	g_assert_true(bacon_module_activate(fixture->module));
	bacon_notify_module_on_stage_completed(observer, fixture->pipeline, 0, 0);
	bacon_notify_module_on_job_finished(hook, &fixture->job, 0);
	g_assert_cmpuint(test_spawns->len, ==, 0);
	check_duration(fixture, 0, TRUE);
	activate_config(fixture, "notify_enabled=true\n");
	check_duration(fixture, 30 * G_USEC_PER_SEC - 1, FALSE);
	check_duration(fixture, 30 * G_USEC_PER_SEC, TRUE);
	activate_config(fixture, NULL);
	check_duration(fixture, 31 * G_USEC_PER_SEC, FALSE);
}

/* Auto-discovered by the existing test build rule. */
int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add("/notify/config-boundaries", NotifyFixture, NULL,
		notify_setup, test_notify_config, notify_teardown);
	g_test_add("/notify/lifecycle", NotifyFixture, NULL,
		notify_setup, test_notify_lifecycle, notify_teardown);
	return g_test_run();
}

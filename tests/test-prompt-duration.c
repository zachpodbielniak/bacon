/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <glib/gstdio.h>

/* Compile the real modules with a deterministic clock, not mock providers. */
static gint64 test_time;

static gint64
test_monotonic_time(void)
{
	return test_time;
}

#define g_get_monotonic_time test_monotonic_time
#define bacon_module_register test_starship_register
#include "../modules/starship/bacon-starship-module.c"
#undef bacon_module_register
#define bacon_module_register test_timer_register
#include "../modules/timer/bacon-timer-module.c"
#undef bacon_module_register
#undef g_get_monotonic_time
#include "../src/core/bacon-pipeline.h"

typedef struct
{
	BaconShell *shell;
	BaconPipeline *pipeline;
	BaconModuleManager *manager;
	BaconModule *starship;
	BaconModule *timer;
	gchar *directory;
	gchar *executable;
	gchar *old_path;
	gchar *old_starship_shell;
} DurationFixture;

/* Resolve a fake executable through normal activation and register real hooks. */
static void
duration_setup(DurationFixture *fixture, gconstpointer data)
{
	g_autoptr(GError) error = NULL;

	(void)data;
	test_time = G_USEC_PER_SEC;
	fixture->old_path = g_strdup(g_getenv("PATH"));
	fixture->old_starship_shell = g_strdup(g_getenv("STARSHIP_SHELL"));
	fixture->directory = g_dir_make_tmp("bacon-duration-XXXXXX", &error);
	g_assert_no_error(error);
	fixture->executable = g_build_filename(fixture->directory, "starship", NULL);
	g_assert_true(g_file_set_contents(fixture->executable,
		"#!/bin/bash\nprintf '%s\\n' \"$@\"\n", -1, &error));
	g_assert_no_error(error);
	g_assert_cmpint(g_chmod(fixture->executable, 0700), ==, 0);
	g_setenv("PATH", fixture->directory, TRUE);
	fixture->shell = bacon_shell_new(0);
	fixture->pipeline = bacon_pipeline_new();
	fixture->manager = bacon_shell_get_module_manager(fixture->shell);
	fixture->starship = g_object_new(test_starship_register(), NULL);
	fixture->timer = g_object_new(test_timer_register(), NULL);
	g_assert_true(bacon_module_manager_register(fixture->manager, fixture->starship));
	g_assert_true(bacon_module_manager_register(fixture->manager, fixture->timer));
	g_assert_true(bacon_module_activate(fixture->starship));
	g_assert_true(bacon_module_activate(fixture->timer));
}

/* Restore environment changes and remove only the fixture's temporary files. */
static void
duration_teardown(DurationFixture *fixture, gconstpointer data)
{
	(void)data;
	g_object_unref(fixture->shell);
	g_object_unref(fixture->pipeline);
	g_object_unref(fixture->starship);
	g_object_unref(fixture->timer);
	if (fixture->old_path != NULL)
		g_setenv("PATH", fixture->old_path, TRUE);
	else
		g_unsetenv("PATH");
	if (fixture->old_starship_shell != NULL)
		g_setenv("STARSHIP_SHELL", fixture->old_starship_shell, TRUE);
	else
		g_unsetenv("STARSHIP_SHELL");
	g_assert_cmpint(g_remove(fixture->executable), ==, 0);
	g_assert_cmpint(g_rmdir(fixture->directory), ==, 0);
	g_free(fixture->old_path);
	g_free(fixture->old_starship_shell);
	g_free(fixture->executable);
	g_free(fixture->directory);
}

/* The executable echoes argv so this checks the actual spawn, not stored state. */
static void
assert_duration(DurationFixture *fixture, gint64 milliseconds)
{
	g_autofree gchar *prompt = NULL;
	g_autofree gchar *expected = NULL;

	prompt = bacon_prompt_provider_render_prompt(
		BACON_PROMPT_PROVIDER(fixture->starship), fixture->shell);
	expected = g_strdup_printf("prompt\n--status=0\n--jobs=0\n--cmd-duration=%"
		G_GINT64_FORMAT, milliseconds);
	g_assert_cmpstr(prompt, ==, expected);
}

/* Later stages must not restart timing; short commands replace long durations. */
static void
test_starship_duration(DurationFixture *fixture, gconstpointer data)
{
	(void)data;
	assert_duration(fixture, 0);
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	assert_duration(fixture, 0);
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 2500123;
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 1);
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	assert_duration(fixture, 2500);
	test_time += 1234877;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 1, 0);
	assert_duration(fixture, 3735);
	assert_duration(fixture, 3735);
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	assert_duration(fixture, 0);
	test_time += 12000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	assert_duration(fixture, 12);
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 999;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	assert_duration(fixture, 0);
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 3000000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	assert_duration(fixture, 3000);
	bacon_module_deactivate(fixture->starship);
	g_assert_true(bacon_module_activate(fixture->starship));
	assert_duration(fixture, 0);
}

/* Suppression consumes the duration, while inactive/absent Starship leaves timer alone. */
static void
test_timer_suppression(DurationFixture *fixture, gconstpointer data)
{
	g_autofree gchar *prompt = NULL;
	g_autoptr(GPtrArray) segments = NULL;
	BaconPromptProvider *timer = BACON_PROMPT_PROVIDER(fixture->timer);

	(void)data;
	g_assert_null(bacon_prompt_provider_render_prompt(timer, fixture->shell));
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 3500000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	/* Composition must end with Starship, with no trailing timer suffix. */
	segments = bacon_module_manager_dispatch_prompt(fixture->manager, fixture->shell);
	g_assert_cmpuint(segments->len, ==, 1);
	g_assert_cmpstr((const gchar *)g_ptr_array_index(segments, 0), ==,
		"prompt\n--status=0\n--jobs=0\n--cmd-duration=3500");
	g_assert_null(bacon_prompt_provider_render_prompt(timer, fixture->shell));
	bacon_module_deactivate(fixture->starship);
	g_assert_null(bacon_prompt_provider_render_prompt(timer, fixture->shell));
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 3500000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	prompt = bacon_prompt_provider_render_prompt(timer, fixture->shell);
	g_assert_cmpstr(prompt, ==, " took 3.5s");
	g_clear_pointer(&prompt, g_free);
	g_assert_null(bacon_prompt_provider_render_prompt(timer, fixture->shell));
	g_assert_true(bacon_module_manager_unregister(fixture->manager, "starship"));
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 62500000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	prompt = bacon_prompt_provider_render_prompt(timer, fixture->shell);
	g_assert_cmpstr(prompt, ==, " took 1m2.5s");
	g_clear_pointer(&prompt, g_free);
	/* An unrendered long duration must also be discarded by a short pipeline. */
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 3500000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	bacon_module_manager_dispatch_pipeline_stage_started(fixture->manager, fixture->pipeline, 0);
	test_time += 1000;
	bacon_module_manager_dispatch_pipeline_stage_completed(fixture->manager, fixture->pipeline, 0, 0);
	g_assert_null(bacon_prompt_provider_render_prompt(timer, fixture->shell));
}

/* The Makefile auto-discovers this suite alongside the other core tests. */
int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add("/prompt-duration/starship-args-reset", DurationFixture, NULL,
		duration_setup, test_starship_duration, duration_teardown);
	g_test_add("/prompt-duration/timer-suppression-reset", DurationFixture, NULL,
		duration_setup, test_timer_suppression, duration_teardown);
	return g_test_run();
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-job-runtime.c - Real background-job runtime tests.
 *
 * Prior suites only exercised the bg/fg/kill/disown builtins' error paths
 * (no-shell, no-jobs, metadata).  These tests actually background a process
 * (`sleep N &`) and verify the job manager tracks it, that `wait` reaps it,
 * that `kill %N` terminates it, and that `disown` removes it — then clean up
 * every child so no lingering process survives across GTest cases.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <glib/gstdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-job-manager.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/commands/bacon-bg-command.h"
#include "../src/commands/bacon-fg-command.h"
#include "../src/commands/bacon-kill-command.h"
#include "../src/commands/bacon-disown-command.h"
#include "../src/commands/bacon-wait-command.h"
#include "../src/commands/bacon-jobs-command.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	bacon_shell_register_builtin(shell, "echo",
		BACON_COMMAND(bacon_echo_command_new()));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));
	bacon_shell_register_builtin(shell, "bg",
		BACON_COMMAND(bacon_bg_command_new()));
	bacon_shell_register_builtin(shell, "fg",
		BACON_COMMAND(bacon_fg_command_new()));
	bacon_shell_register_builtin(shell, "kill",
		BACON_COMMAND(bacon_kill_command_new()));
	bacon_shell_register_builtin(shell, "disown",
		BACON_COMMAND(bacon_disown_command_new()));
	bacon_shell_register_builtin(shell, "wait",
		BACON_COMMAND(bacon_wait_command_new()));
	bacon_shell_register_builtin(shell, "jobs",
		BACON_COMMAND(bacon_jobs_command_new()));

	return shell;
}

/* Number of jobs currently tracked by @shell's job manager. */
static guint
job_count(BaconShell *shell)
{
	BaconJobManager *jm;
	GList *jobs;
	guint n;

	jm = bacon_shell_get_job_manager(shell);
	jobs = bacon_job_manager_list_jobs(jm);
	n = g_list_length(jobs);
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	return n;
}

/* Terminate and reap every tracked job so no child outlives the test. */
static void
reap_all_jobs(BaconShell *shell)
{
	BaconJobManager *jm;
	GList *jobs;
	GList *it;

	jm = bacon_shell_get_job_manager(shell);
	jobs = bacon_job_manager_list_jobs(jm);

	for (it = jobs; it != NULL; it = it->next) {
		BaconJob *job = it->data;

		if (job->pid > 0) {
			kill(job->pid, SIGKILL);
			waitpid((pid_t)job->pid, NULL, 0);
		}
	}
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	bacon_job_manager_reap(jm);
}

/* ---- Tests ---- */

static void
test_job_background_listed(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconJobManager *jm;
	GList *jobs;
	BaconJob *job;

	bacon_shell_execute_line(shell, "sleep 2 &");

	jm = bacon_shell_get_job_manager(shell);
	jobs = bacon_job_manager_list_jobs(jm);
	g_assert_cmpint(g_list_length(jobs), ==, 1);

	job = jobs->data;
	g_assert_cmpint(job->id, ==, 1);
	g_assert(job->pid > 0);
	g_assert_true(job->running);

	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	reap_all_jobs(shell);
}

static void
test_job_multiple_numbering(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconJobManager *jm;
	GList *jobs;
	GList *it;
	guint seen_ids[2] = { 0, 0 };

	bacon_shell_execute_line(shell, "sleep 2 &");
	bacon_shell_execute_line(shell, "sleep 3 &");

	g_assert_cmpuint(job_count(shell), ==, 2);

	jm = bacon_shell_get_job_manager(shell);
	jobs = bacon_job_manager_list_jobs(jm);
	g_assert_cmpint(g_list_length(jobs), ==, 2);

	for (it = jobs; it != NULL; it = it->next) {
		BaconJob *job = it->data;

		g_assert_cmpuint(job->id, >=, 1);
		g_assert_cmpuint(job->id, <=, 2);
		seen_ids[job->id - 1] = 1;
	}
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	/* Both job numbers 1 and 2 are present and distinct. */
	g_assert_cmpuint(seen_ids[0], ==, 1);
	g_assert_cmpuint(seen_ids[1], ==, 1);

	reap_all_jobs(shell);
}

static void
test_job_background_exit_reaped(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* sleep 1 finishes on its own; wait reaps it and returns 0. */
	bacon_shell_execute_line(shell, "sleep 1 &");
	rc = bacon_shell_execute_line(shell, "wait");
	g_assert_cmpint(rc, ==, 0);

	/* After wait, the finished job has been reaped from the table. */
	bacon_job_manager_reap(bacon_shell_get_job_manager(shell));
	g_assert_cmpuint(job_count(shell), ==, 0);
}

static void
test_job_wait_specific(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	bacon_shell_execute_line(shell, "sleep 1 &");
	rc = bacon_shell_execute_line(shell, "wait %1");
	g_assert_cmpint(rc, ==, 0);

	bacon_job_manager_reap(bacon_shell_get_job_manager(shell));
	g_assert_cmpuint(job_count(shell), ==, 0);
}

static void
test_job_kill_job(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	bacon_shell_execute_line(shell, "sleep 5 &");
	g_assert_cmpuint(job_count(shell), ==, 1);

	/* kill %1 terminates the job; the wait that follows returns the
	 * killed status (nonzero). */
	rc = bacon_shell_execute_line(shell, "kill %1");
	g_assert_cmpint(rc, ==, 0);

	rc = bacon_shell_execute_line(shell, "wait");
	g_assert_cmpint(rc, !=, 0);

	reap_all_jobs(shell);
}

static void
test_job_disown_removes(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconJobManager *jm;
	GList *jobs;
	BaconJob *job;
	GPid orphaned = 0;
	gint rc;

	jm = bacon_shell_get_job_manager(shell);

	bacon_shell_execute_line(shell, "sleep 5 &");
	g_assert_cmpuint(job_count(shell), ==, 1);

	/* Capture the pid before disown so we can clean up afterwards. */
	jobs = bacon_job_manager_list_jobs(jm);
	g_assert_cmpint(g_list_length(jobs), ==, 1);
	job = jobs->data;
	orphaned = job->pid;
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	rc = bacon_shell_execute_line(shell, "disown %1");
	g_assert_cmpint(rc, ==, 0);

	/* disown removes the job from the table, but the process keeps
	 * running — we must kill it ourselves. */
	g_assert_cmpuint(job_count(shell), ==, 0);

	if (orphaned > 0) {
		kill(orphaned, SIGKILL);
		waitpid((pid_t)orphaned, NULL, 0);
	}
}

static void
test_job_no_jobs_error(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* fg/bg with no jobs and no controlling tty → error, nonzero exit. */
	rc = bacon_shell_execute_line(shell, "fg");
	g_assert_cmpint(rc, !=, 0);

	rc = bacon_shell_execute_line(shell, "bg");
	g_assert_cmpint(rc, !=, 0);
}

static void
test_job_disown_no_jobs(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* disown with no jobs → error, nonzero. */
	rc = bacon_shell_execute_line(shell, "disown");
	g_assert_cmpint(rc, !=, 0);
}

static void
test_job_wait_no_jobs(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* wait with no background jobs returns 0 (nothing to wait for). */
	rc = bacon_shell_execute_line(shell, "wait");
	g_assert_cmpint(rc, ==, 0);
}

/* Whether the `sleep` that @pid becomes ignores ^C. */
static gboolean
ignores_interrupts(pid_t pid)
{
	g_autofree gchar *path = g_strdup_printf("/proc/%d/status", (int)pid);
	guint i;

	for (i = 0; i < 500; i++) {
		g_autofree gchar *text = NULL;
		const gchar *mask;

		g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
		mask = strstr(text, "SigIgn:");
		g_assert_nonnull(mask);
		/* before that it is still a copy of this program */
		if (g_str_has_prefix(text, "Name:\tsleep\n"))
			return (g_ascii_strtoull(mask + strlen("SigIgn:\t"), NULL, 16) &
			        (1 << (SIGINT - 1))) != 0;
		g_usleep(10000);
	}
	g_error("%d did not start", (int)pid);
	return FALSE;
}

/*
 * Every job had a group of its own, so who killed the group of a script at a
 * time limit left what the script had started.  It is one's only where jobs
 * are controlled.
 */
static void
test_job_process_group(void)
{
	static const BaconFlags modes[] = { BACON_FLAG_NONE, BACON_FLAG_MONITOR };
	guint i;

	for (i = 0; i < G_N_ELEMENTS(modes); i++) {
		g_autoptr(BaconShell) shell = make_shell();
		pid_t pid;

		bacon_shell_set_flags(shell, modes[i]);
		g_assert_cmpint(bacon_shell_execute_line(shell, "sleep 30 &"), ==, 0);
		pid = atoi(bacon_environment_get(bacon_shell_get_environment(shell), "!"));
		g_assert_cmpint(pid, >, 0);
		g_assert_cmpint(getpgid(pid), ==, i == 0 ? getpgrp() : pid);
		g_assert_true(ignores_interrupts(pid) == (i == 0));
		reap_all_jobs(shell);
	}
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	g_test_add_func("/job/process-group",         test_job_process_group);
	g_test_add_func("/job/background-listed",     test_job_background_listed);
	g_test_add_func("/job/multiple-numbering",    test_job_multiple_numbering);
	g_test_add_func("/job/background-exit-reaped", test_job_background_exit_reaped);
	g_test_add_func("/job/wait-specific",         test_job_wait_specific);
	g_test_add_func("/job/kill-job",              test_job_kill_job);
	g_test_add_func("/job/disown-removes",         test_job_disown_removes);
	g_test_add_func("/job/no-jobs-error",          test_job_no_jobs_error);
	g_test_add_func("/job/disown-no-jobs",        test_job_disown_no_jobs);
	g_test_add_func("/job/wait-no-jobs",          test_job_wait_no_jobs);

	return g_test_run();
}
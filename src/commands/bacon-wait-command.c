/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-wait-command.c - wait builtin: wait for background jobs
 *
 * Usage: wait [pid|%%jobid ...]
 *
 * Without arguments, waits for all background jobs.
 * With arguments, waits for those specific processes, which may be given
 * as a numeric PID or a %jobid job spec (resolved via the job manager).
 * Finished jobs are removed from the job table, matching bash.
 */

#define BACON_COMPILATION
#include "bacon-wait-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-job-manager.h"

#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

struct _BaconWaitCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconWaitCommand, bacon_wait_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_wait_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "wait";
}

static const gchar *
bacon_wait_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "wait [pid|%%jobid ...]";
}

static const gchar *
bacon_wait_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Wait for background jobs to complete.";
}

/*
 * finished_job:
 * @status: (out): its status
 *
 * The shell looks after its jobs between two lines, and one that had ended
 * by then is no longer there for waitpid().  Of several jobs that had the
 * same process number the last one is meant.
 *
 * Returns: whether @pid was such a job, which is then forgotten
 */
static gboolean
finished_job(BaconJobManager *mgr, pid_t pid, gint *status)
{
	GList *jobs = bacon_job_manager_list_jobs(mgr);
	const BaconJob *job = NULL;
	GList *l;
	gboolean finished;

	for (l = jobs; l != NULL; l = l->next)
		if (((const BaconJob *)l->data)->pid == pid)
			job = l->data;
	finished = job != NULL && !job->running && !job->stopped && job->exit_code >= 0;
	if (finished) {
		*status = job->exit_code;
		bacon_job_manager_remove_job(mgr, job->id);
	}
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);
	return finished;
}

static gint
bacon_wait_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell_ptr,
                       GError      **error)
{
	BaconShell *shell;
	BaconJobManager *mgr = NULL;
	gint last_status = 0;

	(void)cmd;
	(void)error;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	if (shell != NULL)
		mgr = bacon_shell_get_job_manager(shell);

	if (argc == 1) {
		/* Wait for all background jobs tracked by the job manager,
		 * removing each as it finishes (bash semantics).  With no
		 * job manager, fall back to waiting for any child. */
		if (mgr != NULL) {
			GList *jobs;
			GList *it;

			jobs = bacon_job_manager_list_jobs(mgr);
			for (it = jobs; it != NULL; it = it->next) {
				BaconJob *job = it->data;
				gint status;
				pid_t r;

				if (job->pid <= 0)
					continue;

				r = waitpid(job->pid, &status, 0);
				if (r > 0) {
					if (WIFEXITED(status))
						last_status = WEXITSTATUS(status);
					else if (WIFSIGNALED(status))
						last_status = 128 + WTERMSIG(status);
					bacon_job_manager_remove_job(mgr,
					                              job->id);
				}
			}
			g_list_free_full(jobs,
			                 (GDestroyNotify)bacon_job_free);
		} else {
			gint status;

			while (waitpid(-1, &status, 0) > 0) {
				if (WIFEXITED(status))
					last_status = WEXITSTATUS(status);
				else
					last_status = 128 + WTERMSIG(status);
			}
		}
		return last_status;
	}

	/* Wait for specific jobs/pids. */
	{
		gint i;

		for (i = 1; i < argc; i++) {
			pid_t pid = 0;
			guint job_id = 0;
			gboolean is_jobspec = FALSE;
			gint status;
			pid_t r;

			if (argv[i][0] == '%') {
				BaconJob *job;

				is_jobspec = TRUE;
				job_id = (guint)g_ascii_strtoull(argv[i] + 1,
				                                 NULL, 10);

				if (mgr == NULL) {
					g_printerr("wait: %s: no job control\n",
					           argv[i]);
					last_status = 1;
					continue;
				}

				job = bacon_job_manager_get_job(mgr, job_id);
				if (job == NULL) {
					g_printerr("wait: %s: no such job\n",
					           argv[i]);
					last_status = 127;
					continue;
				}
				pid = job->pid;
				bacon_job_free(job);
			} else {
				gchar *end;
				gint64 val;

				val = g_ascii_strtoll(argv[i], &end, 10);
				if (*end != '\0' || val == 0) {
					g_printerr("wait: %s: not a pid\n",
					           argv[i]);
					last_status = 1;
					continue;
				}
				pid = (pid_t)val;
			}

			if (mgr != NULL && finished_job(mgr, pid, &last_status))
				continue;

			r = waitpid(pid, &status, 0);
			if (r < 0) {
				if (errno == ECHILD)
					g_printerr("wait: pid %d is not a child\n",
					           (int)pid);
				last_status = 127;
				continue;
			}

			if (WIFEXITED(status))
				last_status = WEXITSTATUS(status);
			else if (WIFSIGNALED(status))
				last_status = 128 + WTERMSIG(status);

			/* A job spec that completed leaves the table. */
			if (is_jobspec && mgr != NULL)
				bacon_job_manager_remove_job(mgr, job_id);
		}
	}

	return last_status;
}

static void
bacon_wait_command_class_init(BaconWaitCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_wait_command_run;
	cmd_class->get_name  = bacon_wait_command_get_name;
	cmd_class->get_usage = bacon_wait_command_get_usage;
	cmd_class->get_help  = bacon_wait_command_get_help;
}

static void
bacon_wait_command_init(BaconWaitCommand *self)
{
	(void)self;
}

BaconWaitCommand *
bacon_wait_command_new(void)
{
	return g_object_new(BACON_TYPE_WAIT_COMMAND, NULL);
}

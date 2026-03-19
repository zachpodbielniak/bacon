/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bg-command.c - bg builtin: resume stopped jobs in background
 *
 * Usage: bg [%jobid]
 * If no jobid is given, resumes the most recent stopped job.
 */

#define BACON_COMPILATION
#include "bacon-bg-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-job-manager.h"

struct _BaconBgCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconBgCommand, bacon_bg_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_bg_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "bg";
}

static const gchar *
bacon_bg_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "bg [%jobid]";
}

static const gchar *
bacon_bg_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Resume a stopped job in the background.";
}

static gint
bacon_bg_command_run(BaconCommand  *cmd,
                     gint          argc,
                     gchar       **argv,
                     gpointer      shell,
                     GError      **error)
{
	BaconJobManager *mgr;
	BaconJob *job;
	guint id;

	(void)cmd;
	(void)error;

	if (shell == NULL) {
		g_printerr("bg: no shell context\n");
		return 1;
	}

	mgr = bacon_shell_get_job_manager(BACON_SHELL(shell));

	if (argc > 1 && argv[1][0] == '%') {
		/* parse %N job spec */
		id = (guint)g_ascii_strtoull(argv[1] + 1, NULL, 10);
	} else if (argc > 1) {
		g_printerr("bg: %s: invalid job spec\n", argv[1]);
		return 1;
	} else {
		/* no argument — use most recent stopped job */
		GList *jobs;
		GList *l;
		BaconJob *latest;

		jobs = bacon_job_manager_list_jobs(mgr);
		latest = NULL;
		for (l = jobs; l != NULL; l = l->next) {
			BaconJob *j = l->data;
			if (j->stopped) {
				if (latest == NULL || j->id > latest->id)
					latest = j;
			}
		}

		if (latest == NULL) {
			g_printerr("bg: no stopped jobs\n");
			g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);
			return 1;
		}

		id = latest->id;
		g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);
	}

	job = bacon_job_manager_get_job(mgr, id);
	if (job == NULL) {
		g_printerr("bg: %%%u: no such job\n", id);
		return 1;
	}

	bacon_job_manager_background(mgr, id);
	g_print("[%u] %s &\n", job->id, job->command);

	bacon_job_free(job);
	return 0;
}

static void
bacon_bg_command_class_init(BaconBgCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_bg_command_run;
	cmd_class->get_name  = bacon_bg_command_get_name;
	cmd_class->get_usage = bacon_bg_command_get_usage;
	cmd_class->get_help  = bacon_bg_command_get_help;
}

static void
bacon_bg_command_init(BaconBgCommand *self)
{
	(void)self;
}

BaconBgCommand *
bacon_bg_command_new(void)
{
	return g_object_new(BACON_TYPE_BG_COMMAND, NULL);
}

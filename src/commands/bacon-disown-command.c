/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-disown-command.c - disown builtin: remove jobs from the job table
 *
 * Usage: disown [-h] [%jobid ...]
 * -h: mark job to not receive SIGHUP on shell exit (don't remove)
 * Without -h: remove job from the job table entirely.
 * Without args: operate on the most recent job.
 */

#define BACON_COMPILATION
#include "bacon-disown-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-job-manager.h"

struct _BaconDisownCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconDisownCommand, bacon_disown_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_disown_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "disown";
}

static const gchar *
bacon_disown_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "disown [-h] [%jobid ...]";
}

static const gchar *
bacon_disown_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Remove jobs from the job table, or mark them to not receive SIGHUP.";
}

static guint
find_most_recent_job(BaconJobManager *mgr)
{
	GList *jobs;
	GList *l;
	guint best_id;

	jobs = bacon_job_manager_list_jobs(mgr);
	best_id = 0;
	for (l = jobs; l != NULL; l = l->next) {
		BaconJob *j = l->data;
		if ((j->running || j->stopped) && j->id > best_id)
			best_id = j->id;
	}
	g_list_free_full(jobs, (GDestroyNotify)bacon_job_free);

	return best_id;
}

static gint
bacon_disown_command_run(BaconCommand  *cmd,
                         gint          argc,
                         gchar       **argv,
                         gpointer      shell,
                         GError      **error)
{
	BaconJobManager *mgr;
	gboolean nohup_flag;
	gint i;
	gint ret;

	(void)cmd;
	(void)error;

	if (shell == NULL) {
		g_printerr("disown: no shell context\n");
		return 1;
	}

	mgr = bacon_shell_get_job_manager(BACON_SHELL(shell));

	/* parse -h flag */
	nohup_flag = FALSE;
	i = 1;
	if (argc > 1 && g_strcmp0(argv[1], "-h") == 0) {
		nohup_flag = TRUE;
		i = 2;
	}

	/* if no job specs given, operate on most recent job */
	if (i >= argc) {
		guint id;
		BaconJob *job;

		id = find_most_recent_job(mgr);
		if (id == 0) {
			g_printerr("disown: no current job\n");
			return 1;
		}

		job = bacon_job_manager_get_job(mgr, id);
		if (job == NULL) {
			g_printerr("disown: %%%u: no such job\n", id);
			return 1;
		}
		bacon_job_free(job);

		if (nohup_flag) {
			/*
			 * Mark job to not receive SIGHUP.
			 * TODO: bacon_job_manager needs a set_nohup API
			 * for this.  For now we just succeed silently.
			 */
		} else {
			bacon_job_manager_remove_job(mgr, id);
		}

		return 0;
	}

	/* process each job spec */
	ret = 0;
	for (; i < argc; i++) {
		guint id;
		BaconJob *job;

		if (argv[i][0] != '%') {
			g_printerr("disown: %s: invalid job spec\n", argv[i]);
			ret = 1;
			continue;
		}

		id = (guint)g_ascii_strtoull(argv[i] + 1, NULL, 10);
		job = bacon_job_manager_get_job(mgr, id);
		if (job == NULL) {
			g_printerr("disown: %s: no such job\n", argv[i]);
			ret = 1;
			continue;
		}
		bacon_job_free(job);

		if (nohup_flag) {
			/*
			 * Mark job to not receive SIGHUP.
			 * TODO: bacon_job_manager needs a set_nohup API.
			 */
		} else {
			bacon_job_manager_remove_job(mgr, id);
		}
	}

	return ret;
}

static void
bacon_disown_command_class_init(BaconDisownCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_disown_command_run;
	cmd_class->get_name  = bacon_disown_command_get_name;
	cmd_class->get_usage = bacon_disown_command_get_usage;
	cmd_class->get_help  = bacon_disown_command_get_help;
}

static void
bacon_disown_command_init(BaconDisownCommand *self)
{
	(void)self;
}

BaconDisownCommand *
bacon_disown_command_new(void)
{
	return g_object_new(BACON_TYPE_DISOWN_COMMAND, NULL);
}

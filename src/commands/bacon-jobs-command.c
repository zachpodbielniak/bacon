/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-jobs-command.c - jobs builtin: list background jobs */

#define BACON_COMPILATION
#include "bacon-jobs-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-job-manager.h"

/**
 * SECTION:bacon-jobs-command
 * @title: BaconJobsCommand
 * @short_description: The jobs builtin
 *
 * Lists background jobs and their status.  In a full shell, this
 * would query the BaconJobManager for active jobs.  Currently it
 * prints a placeholder message since the job manager integration
 * is pending.
 */

struct _BaconJobsCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconJobsCommand, bacon_jobs_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_jobs_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "jobs";
}

static const gchar *
bacon_jobs_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "jobs";
}

static const gchar *
bacon_jobs_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "List active background jobs.";
}

static gint
bacon_jobs_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
    BaconJobManager *mgr;
    GList *jobs;
    GList *l;

    (void)cmd;
    (void)argc;
    (void)argv;
    (void)error;

    if (shell == NULL)
        return 0;

    mgr = bacon_shell_get_job_manager(BACON_SHELL(shell));
    if (mgr == NULL)
        return 0;

    /* Reap finished children first */
    bacon_job_manager_reap(mgr);

    jobs = bacon_job_manager_list_jobs(mgr);
    for (l = jobs; l != NULL; l = l->next) {
        BaconJob *job;
        const gchar *status;

        job = l->data;
        if (job->running)
            status = "Running";
        else if (job->stopped)
            status = "Stopped";
        else
            status = "Done";

        g_print("[%u]  %s\t\t%s\n", job->id, status, job->command);
        bacon_job_free(job);
    }
    g_list_free(jobs);

    return 0;
}

static void
bacon_jobs_command_class_init(BaconJobsCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_jobs_command_run;
    cmd_class->get_name  = bacon_jobs_command_get_name;
    cmd_class->get_usage = bacon_jobs_command_get_usage;
    cmd_class->get_help  = bacon_jobs_command_get_help;
}

static void
bacon_jobs_command_init(BaconJobsCommand *self)
{
    (void)self;
}

BaconJobsCommand *
bacon_jobs_command_new(void)
{
    return g_object_new(BACON_TYPE_JOBS_COMMAND, NULL);
}

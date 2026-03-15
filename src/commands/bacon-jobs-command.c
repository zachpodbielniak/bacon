/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-jobs-command.c - jobs builtin: list background jobs */

#define BACON_COMPILATION
#include "bacon-jobs-command.h"
#include "../bacon-types.h"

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
    (void)cmd;
    (void)argc;
    (void)argv;
    (void)error;

    /*
     * In a full implementation this would iterate the job table
     * from BaconJobManager on the shell and print each job's
     * status.  For now we just note that no jobs are running.
     */
    if (shell == NULL) {
        /* No shell context - no jobs to show */
        return 0;
    }

    /*
     * TODO: When BaconShell and BaconJobManager are connected:
     *   job_mgr = bacon_shell_get_job_manager(shell);
     *   jobs = bacon_job_manager_get_jobs(job_mgr);
     *   for each job: print "[N] status command"
     */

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

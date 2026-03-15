/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-jobs-command.c - jobs builtin: list background jobs */

#define CRSH_COMPILATION
#include "crsh-jobs-command.h"
#include "../crsh-types.h"

/**
 * SECTION:crsh-jobs-command
 * @title: CrshJobsCommand
 * @short_description: The jobs builtin
 *
 * Lists background jobs and their status.  In a full shell, this
 * would query the CrshJobManager for active jobs.  Currently it
 * prints a placeholder message since the job manager integration
 * is pending.
 */

struct _CrshJobsCommand
{
    CrshCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(CrshJobsCommand, crsh_jobs_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_jobs_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "jobs";
}

static const gchar *
crsh_jobs_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "jobs";
}

static const gchar *
crsh_jobs_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "List active background jobs.";
}

static gint
crsh_jobs_command_run(CrshCommand  *cmd,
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
     * from CrshJobManager on the shell and print each job's
     * status.  For now we just note that no jobs are running.
     */
    if (shell == NULL) {
        /* No shell context - no jobs to show */
        return 0;
    }

    /*
     * TODO: When CrshShell and CrshJobManager are connected:
     *   job_mgr = crsh_shell_get_job_manager(shell);
     *   jobs = crsh_job_manager_get_jobs(job_mgr);
     *   for each job: print "[N] status command"
     */

    return 0;
}

static void
crsh_jobs_command_class_init(CrshJobsCommandClass *klass)
{
    CrshCommandClass *cmd_class;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_jobs_command_run;
    cmd_class->get_name  = crsh_jobs_command_get_name;
    cmd_class->get_usage = crsh_jobs_command_get_usage;
    cmd_class->get_help  = crsh_jobs_command_get_help;
}

static void
crsh_jobs_command_init(CrshJobsCommand *self)
{
    (void)self;
}

CrshJobsCommand *
crsh_jobs_command_new(void)
{
    return g_object_new(CRSH_TYPE_JOBS_COMMAND, NULL);
}

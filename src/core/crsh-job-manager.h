/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-job-manager.h - Background job tracking */

#ifndef CRSH_JOB_MANAGER_H
#define CRSH_JOB_MANAGER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_JOB_MANAGER (crsh_job_manager_get_type())

G_DECLARE_FINAL_TYPE(CrshJobManager, crsh_job_manager, CRSH, JOB_MANAGER, GObject)

/**
 * CrshJob:
 * @id: unique job identifier
 * @pid: process ID of the job leader
 * @command: the command line that was run
 * @running: %TRUE if the job is currently running
 * @stopped: %TRUE if the job has been suspended
 * @exit_code: exit code (valid only if !running && !stopped)
 *
 * Plain struct describing a background job.  Not a GObject — just
 * a simple value type owned by the #CrshJobManager.
 */
typedef struct _CrshJob CrshJob;

struct _CrshJob
{
    guint     id;
    GPid      pid;
    gchar    *command;
    gboolean  running;
    gboolean  stopped;
    gint      exit_code;
};

/**
 * crsh_job_free:
 * @job: (nullable): a #CrshJob, or %NULL
 *
 * Frees @job and its string members.
 */
void crsh_job_free (CrshJob *job);

/**
 * crsh_job_copy:
 * @job: a #CrshJob
 *
 * Creates a deep copy of @job.
 *
 * Returns: (transfer full): a newly allocated copy.
 *     Free with crsh_job_free().
 */
CrshJob *crsh_job_copy (const CrshJob *job);

/**
 * crsh_job_manager_new:
 *
 * Creates a new #CrshJobManager.
 *
 * Returns: (transfer full): a new #CrshJobManager
 */
CrshJobManager *crsh_job_manager_new (void);

/**
 * crsh_job_manager_add_job:
 * @self: a #CrshJobManager
 * @pid: the process ID of the job
 * @command: the command string
 *
 * Registers a new background job.  The #CrshJobManager::job-started
 * signal is emitted.
 *
 * Returns: the assigned job ID
 */
guint crsh_job_manager_add_job (CrshJobManager *self,
                                 GPid            pid,
                                 const gchar    *command);

/**
 * crsh_job_manager_list_jobs:
 * @self: a #CrshJobManager
 *
 * Returns a list of all tracked jobs (running, stopped, and
 * finished).
 *
 * Returns: (transfer full) (element-type CrshJob): a #GList of
 *     #CrshJob copies.  Free each element with crsh_job_free()
 *     and the list with g_list_free().
 */
GList *crsh_job_manager_list_jobs (CrshJobManager *self);

/**
 * crsh_job_manager_get_job:
 * @self: a #CrshJobManager
 * @id: the job ID
 *
 * Retrieves a copy of the job with the given @id.
 *
 * Returns: (transfer full) (nullable): a #CrshJob copy, or %NULL
 *     if @id is not found.  Free with crsh_job_free().
 */
CrshJob *crsh_job_manager_get_job (CrshJobManager *self,
                                    guint           id);

/**
 * crsh_job_manager_foreground:
 * @self: a #CrshJobManager
 * @id: the job ID to bring to the foreground
 *
 * Brings a stopped or background job to the foreground by sending
 * SIGCONT and waiting for it to finish.
 */
void crsh_job_manager_foreground (CrshJobManager *self,
                                   guint           id);

/**
 * crsh_job_manager_background:
 * @self: a #CrshJobManager
 * @id: the job ID to continue in the background
 *
 * Sends SIGCONT to a stopped job so it resumes in the background.
 */
void crsh_job_manager_background (CrshJobManager *self,
                                    guint           id);

/**
 * crsh_job_manager_reap:
 * @self: a #CrshJobManager
 *
 * Checks for finished or stopped child processes (via waitpid with
 * WNOHANG | WUNTRACED) and updates the internal state.  Emits
 * #CrshJobManager::job-finished or #CrshJobManager::job-stopped
 * signals as appropriate.
 */
void crsh_job_manager_reap (CrshJobManager *self);

G_END_DECLS

#endif /* CRSH_JOB_MANAGER_H */

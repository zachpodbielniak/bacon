/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-job-manager.h - Background job tracking */

#ifndef BACON_JOB_MANAGER_H
#define BACON_JOB_MANAGER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_JOB_MANAGER (bacon_job_manager_get_type())

G_DECLARE_FINAL_TYPE(BaconJobManager, bacon_job_manager, BACON, JOB_MANAGER, GObject)

/**
 * BaconJob:
 * @id: unique job identifier
 * @pid: process ID of the job leader
 * @command: the command line that was run
 * @running: %TRUE if the job is currently running
 * @stopped: %TRUE if the job has been suspended
 * @exit_code: exit code (valid only if !running && !stopped)
 *
 * Plain struct describing a background job.  Not a GObject — just
 * a simple value type owned by the #BaconJobManager.
 */
typedef struct _BaconJob BaconJob;

struct _BaconJob
{
    guint     id;
    GPid      pid;
    gchar    *command;
    gboolean  running;
    gboolean  stopped;
    gint      exit_code;
};

/**
 * bacon_job_free:
 * @job: (nullable): a #BaconJob, or %NULL
 *
 * Frees @job and its string members.
 */
void bacon_job_free (BaconJob *job);

/**
 * bacon_job_copy:
 * @job: a #BaconJob
 *
 * Creates a deep copy of @job.
 *
 * Returns: (transfer full): a newly allocated copy.
 *     Free with bacon_job_free().
 */
BaconJob *bacon_job_copy (const BaconJob *job);

/**
 * bacon_job_manager_new:
 *
 * Creates a new #BaconJobManager.
 *
 * Returns: (transfer full): a new #BaconJobManager
 */
BaconJobManager *bacon_job_manager_new (void);

/**
 * bacon_job_manager_add_job:
 * @self: a #BaconJobManager
 * @pid: the process ID of the job
 * @command: the command string
 *
 * Registers a new background job.  The #BaconJobManager::job-started
 * signal is emitted.
 *
 * Returns: the assigned job ID
 */
guint bacon_job_manager_add_job (BaconJobManager *self,
                                 GPid            pid,
                                 const gchar    *command);

/**
 * bacon_job_manager_list_jobs:
 * @self: a #BaconJobManager
 *
 * Returns a list of all tracked jobs (running, stopped, and
 * finished).
 *
 * Returns: (transfer full) (element-type BaconJob): a #GList of
 *     #BaconJob copies.  Free each element with bacon_job_free()
 *     and the list with g_list_free().
 */
GList *bacon_job_manager_list_jobs (BaconJobManager *self);

/**
 * bacon_job_manager_get_job:
 * @self: a #BaconJobManager
 * @id: the job ID
 *
 * Retrieves a copy of the job with the given @id.
 *
 * Returns: (transfer full) (nullable): a #BaconJob copy, or %NULL
 *     if @id is not found.  Free with bacon_job_free().
 */
BaconJob *bacon_job_manager_get_job (BaconJobManager *self,
                                    guint           id);

/**
 * bacon_job_manager_foreground:
 * @self: a #BaconJobManager
 * @id: the job ID to bring to the foreground
 *
 * Brings a stopped or background job to the foreground by sending
 * SIGCONT and waiting for it to finish.
 */
void bacon_job_manager_foreground (BaconJobManager *self,
                                   guint           id);

/**
 * bacon_job_manager_background:
 * @self: a #BaconJobManager
 * @id: the job ID to continue in the background
 *
 * Sends SIGCONT to a stopped job so it resumes in the background.
 */
void bacon_job_manager_background (BaconJobManager *self,
                                    guint           id);

/**
 * bacon_job_manager_remove_job:
 * @self: a #BaconJobManager
 * @id: the job ID to remove
 *
 * Removes a job from the job table without signaling or waiting.
 * Used by the disown builtin.
 *
 * Returns: %TRUE if the job was found and removed
 */
gboolean bacon_job_manager_remove_job (BaconJobManager *self,
                                        guint           id);

/**
 * bacon_job_manager_reap:
 * @self: a #BaconJobManager
 *
 * Checks for finished or stopped child processes (via waitpid with
 * WNOHANG | WUNTRACED) and updates the internal state.  Emits
 * #BaconJobManager::job-finished or #BaconJobManager::job-stopped
 * signals as appropriate.
 */
void bacon_job_manager_reap (BaconJobManager *self);

G_END_DECLS

#endif /* BACON_JOB_MANAGER_H */

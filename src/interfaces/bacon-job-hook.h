/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-job-hook.h - BaconJobHook GInterface */

#ifndef BACON_JOB_HOOK_H
#define BACON_JOB_HOOK_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_JOB_HOOK (bacon_job_hook_get_type())

G_DECLARE_INTERFACE(BaconJobHook, bacon_job_hook, BACON, JOB_HOOK, GObject)

/**
 * BaconJobHookInterface:
 * @parent_iface: the parent interface
 * @on_job_started: called when a background job starts
 * @on_job_finished: called when a background job finishes
 * @on_job_stopped: called when a background job is stopped (suspended)
 *
 * The virtual function table for the #BaconJobHook interface.
 * Job hooks are notified of background job lifecycle events, enabling
 * features like desktop notifications, job logging, or automatic
 * cleanup on completion.
 */
struct _BaconJobHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_job_started)  (BaconJobHook *self,
                             gpointer     job);

    void (*on_job_finished) (BaconJobHook *self,
                             gpointer     job,
                             gint         exit_code);

    void (*on_job_stopped)  (BaconJobHook *self,
                             gpointer     job);
};

/**
 * bacon_job_hook_on_job_started:
 * @self: a #BaconJobHook
 * @job: the job that was started
 *
 * Notifies the hook that a new background job has been started.
 */
void bacon_job_hook_on_job_started (BaconJobHook *self,
                                   gpointer     job);

/**
 * bacon_job_hook_on_job_finished:
 * @self: a #BaconJobHook
 * @job: the job that finished
 * @exit_code: the exit code of the finished job
 *
 * Notifies the hook that a background job has finished execution.
 * The @exit_code indicates the job's termination status.
 */
void bacon_job_hook_on_job_finished (BaconJobHook *self,
                                    gpointer     job,
                                    gint         exit_code);

/**
 * bacon_job_hook_on_job_stopped:
 * @self: a #BaconJobHook
 * @job: the job that was stopped
 *
 * Notifies the hook that a background job has been stopped
 * (suspended, e.g., by SIGTSTP).
 */
void bacon_job_hook_on_job_stopped (BaconJobHook *self,
                                   gpointer     job);

G_END_DECLS

#endif /* BACON_JOB_HOOK_H */

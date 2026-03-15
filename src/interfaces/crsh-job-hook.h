/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-job-hook.h - CrshJobHook GInterface */

#ifndef CRSH_JOB_HOOK_H
#define CRSH_JOB_HOOK_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_JOB_HOOK (crsh_job_hook_get_type())

G_DECLARE_INTERFACE(CrshJobHook, crsh_job_hook, CRSH, JOB_HOOK, GObject)

/**
 * CrshJobHookInterface:
 * @parent_iface: the parent interface
 * @on_job_started: called when a background job starts
 * @on_job_finished: called when a background job finishes
 * @on_job_stopped: called when a background job is stopped (suspended)
 *
 * The virtual function table for the #CrshJobHook interface.
 * Job hooks are notified of background job lifecycle events, enabling
 * features like desktop notifications, job logging, or automatic
 * cleanup on completion.
 */
struct _CrshJobHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_job_started)  (CrshJobHook *self,
                             gpointer     job);

    void (*on_job_finished) (CrshJobHook *self,
                             gpointer     job,
                             gint         exit_code);

    void (*on_job_stopped)  (CrshJobHook *self,
                             gpointer     job);
};

/**
 * crsh_job_hook_on_job_started:
 * @self: a #CrshJobHook
 * @job: the job that was started
 *
 * Notifies the hook that a new background job has been started.
 */
void crsh_job_hook_on_job_started (CrshJobHook *self,
                                   gpointer     job);

/**
 * crsh_job_hook_on_job_finished:
 * @self: a #CrshJobHook
 * @job: the job that finished
 * @exit_code: the exit code of the finished job
 *
 * Notifies the hook that a background job has finished execution.
 * The @exit_code indicates the job's termination status.
 */
void crsh_job_hook_on_job_finished (CrshJobHook *self,
                                    gpointer     job,
                                    gint         exit_code);

/**
 * crsh_job_hook_on_job_stopped:
 * @self: a #CrshJobHook
 * @job: the job that was stopped
 *
 * Notifies the hook that a background job has been stopped
 * (suspended, e.g., by SIGTSTP).
 */
void crsh_job_hook_on_job_stopped (CrshJobHook *self,
                                   gpointer     job);

G_END_DECLS

#endif /* CRSH_JOB_HOOK_H */

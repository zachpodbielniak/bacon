/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-job-hook.c - CrshJobHook GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-job-hook.h"

/**
 * SECTION:crsh-job-hook
 * @title: CrshJobHook
 * @short_description: Interface for observing background job lifecycle
 *
 * #CrshJobHook is a GInterface for modules that need to react to
 * background job lifecycle events. Implementations can send desktop
 * notifications when long-running jobs complete, maintain a job
 * history log, or trigger cleanup actions.
 *
 * All registered job hooks are notified in order when a job starts,
 * finishes, or is stopped (suspended).
 */

G_DEFINE_INTERFACE(CrshJobHook, crsh_job_hook, G_TYPE_OBJECT)

static void
crsh_job_hook_default_init(
    CrshJobHookInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
crsh_job_hook_on_job_started(
    CrshJobHook *self,
    gpointer     job
){
    CrshJobHookInterface *iface;

    g_return_if_fail(CRSH_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = CRSH_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_started != NULL)
        iface->on_job_started(self, job);
}

void
crsh_job_hook_on_job_finished(
    CrshJobHook *self,
    gpointer     job,
    gint         exit_code
){
    CrshJobHookInterface *iface;

    g_return_if_fail(CRSH_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = CRSH_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_finished != NULL)
        iface->on_job_finished(self, job, exit_code);
}

void
crsh_job_hook_on_job_stopped(
    CrshJobHook *self,
    gpointer     job
){
    CrshJobHookInterface *iface;

    g_return_if_fail(CRSH_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = CRSH_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_stopped != NULL)
        iface->on_job_stopped(self, job);
}

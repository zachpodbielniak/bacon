/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-job-hook.c - BaconJobHook GInterface implementation */

#define BACON_COMPILATION
#include "bacon-job-hook.h"

/**
 * SECTION:bacon-job-hook
 * @title: BaconJobHook
 * @short_description: Interface for observing background job lifecycle
 *
 * #BaconJobHook is a GInterface for modules that need to react to
 * background job lifecycle events. Implementations can send desktop
 * notifications when long-running jobs complete, maintain a job
 * history log, or trigger cleanup actions.
 *
 * All registered job hooks are notified in order when a job starts,
 * finishes, or is stopped (suspended).
 */

G_DEFINE_INTERFACE(BaconJobHook, bacon_job_hook, G_TYPE_OBJECT)

static void
bacon_job_hook_default_init(
    BaconJobHookInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
bacon_job_hook_on_job_started(
    BaconJobHook *self,
    gpointer     job
){
    BaconJobHookInterface *iface;

    g_return_if_fail(BACON_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = BACON_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_started != NULL)
        iface->on_job_started(self, job);
}

void
bacon_job_hook_on_job_finished(
    BaconJobHook *self,
    gpointer     job,
    gint         exit_code
){
    BaconJobHookInterface *iface;

    g_return_if_fail(BACON_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = BACON_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_finished != NULL)
        iface->on_job_finished(self, job, exit_code);
}

void
bacon_job_hook_on_job_stopped(
    BaconJobHook *self,
    gpointer     job
){
    BaconJobHookInterface *iface;

    g_return_if_fail(BACON_IS_JOB_HOOK(self));
    g_return_if_fail(job != NULL);

    iface = BACON_JOB_HOOK_GET_IFACE(self);
    if (iface->on_job_stopped != NULL)
        iface->on_job_stopped(self, job);
}

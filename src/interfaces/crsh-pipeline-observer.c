/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline-observer.c - CrshPipelineObserver GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-pipeline-observer.h"

/**
 * SECTION:crsh-pipeline-observer
 * @title: CrshPipelineObserver
 * @short_description: Interface for observing pipeline stage execution
 *
 * #CrshPipelineObserver is a GInterface for modules that observe the
 * execution of individual stages within a pipeline. Implementations
 * can measure execution time per stage, display progress indicators,
 * or collect profiling data for pipeline optimization.
 *
 * All registered pipeline observers are notified in order as each
 * stage starts and completes.
 */

G_DEFINE_INTERFACE(CrshPipelineObserver, crsh_pipeline_observer, G_TYPE_OBJECT)

static void
crsh_pipeline_observer_default_init(
    CrshPipelineObserverInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
crsh_pipeline_observer_on_stage_started(
    CrshPipelineObserver *self,
    gpointer              pipeline,
    guint                 stage_index
){
    CrshPipelineObserverInterface *iface;

    g_return_if_fail(CRSH_IS_PIPELINE_OBSERVER(self));
    g_return_if_fail(pipeline != NULL);

    iface = CRSH_PIPELINE_OBSERVER_GET_IFACE(self);
    if (iface->on_stage_started != NULL)
        iface->on_stage_started(self, pipeline, stage_index);
}

void
crsh_pipeline_observer_on_stage_completed(
    CrshPipelineObserver *self,
    gpointer              pipeline,
    guint                 stage_index,
    gint                  exit_code
){
    CrshPipelineObserverInterface *iface;

    g_return_if_fail(CRSH_IS_PIPELINE_OBSERVER(self));
    g_return_if_fail(pipeline != NULL);

    iface = CRSH_PIPELINE_OBSERVER_GET_IFACE(self);
    if (iface->on_stage_completed != NULL)
        iface->on_stage_completed(self, pipeline, stage_index, exit_code);
}

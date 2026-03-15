/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-observer.c - BaconPipelineObserver GInterface implementation */

#define BACON_COMPILATION
#include "bacon-pipeline-observer.h"

/**
 * SECTION:bacon-pipeline-observer
 * @title: BaconPipelineObserver
 * @short_description: Interface for observing pipeline stage execution
 *
 * #BaconPipelineObserver is a GInterface for modules that observe the
 * execution of individual stages within a pipeline. Implementations
 * can measure execution time per stage, display progress indicators,
 * or collect profiling data for pipeline optimization.
 *
 * All registered pipeline observers are notified in order as each
 * stage starts and completes.
 */

G_DEFINE_INTERFACE(BaconPipelineObserver, bacon_pipeline_observer, G_TYPE_OBJECT)

static void
bacon_pipeline_observer_default_init(
    BaconPipelineObserverInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
bacon_pipeline_observer_on_stage_started(
    BaconPipelineObserver *self,
    gpointer              pipeline,
    guint                 stage_index
){
    BaconPipelineObserverInterface *iface;

    g_return_if_fail(BACON_IS_PIPELINE_OBSERVER(self));
    g_return_if_fail(pipeline != NULL);

    iface = BACON_PIPELINE_OBSERVER_GET_IFACE(self);
    if (iface->on_stage_started != NULL)
        iface->on_stage_started(self, pipeline, stage_index);
}

void
bacon_pipeline_observer_on_stage_completed(
    BaconPipelineObserver *self,
    gpointer              pipeline,
    guint                 stage_index,
    gint                  exit_code
){
    BaconPipelineObserverInterface *iface;

    g_return_if_fail(BACON_IS_PIPELINE_OBSERVER(self));
    g_return_if_fail(pipeline != NULL);

    iface = BACON_PIPELINE_OBSERVER_GET_IFACE(self);
    if (iface->on_stage_completed != NULL)
        iface->on_stage_completed(self, pipeline, stage_index, exit_code);
}

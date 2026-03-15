/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-observer.h - BaconPipelineObserver GInterface */

#ifndef BACON_PIPELINE_OBSERVER_H
#define BACON_PIPELINE_OBSERVER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_PIPELINE_OBSERVER (bacon_pipeline_observer_get_type())

G_DECLARE_INTERFACE(BaconPipelineObserver, bacon_pipeline_observer, BACON, PIPELINE_OBSERVER, GObject)

/**
 * BaconPipelineObserverInterface:
 * @parent_iface: the parent interface
 * @on_stage_started: called when a pipeline stage begins execution
 * @on_stage_completed: called when a pipeline stage finishes execution
 *
 * The virtual function table for the #BaconPipelineObserver interface.
 * Pipeline observers receive notifications as each stage of a pipeline
 * starts and completes, enabling features like execution timing,
 * progress display, or pipeline profiling.
 */
struct _BaconPipelineObserverInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_stage_started)   (BaconPipelineObserver *self,
                                gpointer              pipeline,
                                guint                 stage_index);

    void (*on_stage_completed) (BaconPipelineObserver *self,
                                gpointer              pipeline,
                                guint                 stage_index,
                                gint                  exit_code);
};

/**
 * bacon_pipeline_observer_on_stage_started:
 * @self: a #BaconPipelineObserver
 * @pipeline: the pipeline being executed
 * @stage_index: zero-based index of the stage that started
 *
 * Notifies the observer that a pipeline stage has begun execution.
 */
void bacon_pipeline_observer_on_stage_started (BaconPipelineObserver *self,
                                              gpointer              pipeline,
                                              guint                 stage_index);

/**
 * bacon_pipeline_observer_on_stage_completed:
 * @self: a #BaconPipelineObserver
 * @pipeline: the pipeline being executed
 * @stage_index: zero-based index of the stage that completed
 * @exit_code: the exit code of the completed stage
 *
 * Notifies the observer that a pipeline stage has finished execution
 * with the given @exit_code.
 */
void bacon_pipeline_observer_on_stage_completed (BaconPipelineObserver *self,
                                                gpointer              pipeline,
                                                guint                 stage_index,
                                                gint                  exit_code);

G_END_DECLS

#endif /* BACON_PIPELINE_OBSERVER_H */

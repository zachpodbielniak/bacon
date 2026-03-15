/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline-observer.h - CrshPipelineObserver GInterface */

#ifndef CRSH_PIPELINE_OBSERVER_H
#define CRSH_PIPELINE_OBSERVER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_PIPELINE_OBSERVER (crsh_pipeline_observer_get_type())

G_DECLARE_INTERFACE(CrshPipelineObserver, crsh_pipeline_observer, CRSH, PIPELINE_OBSERVER, GObject)

/**
 * CrshPipelineObserverInterface:
 * @parent_iface: the parent interface
 * @on_stage_started: called when a pipeline stage begins execution
 * @on_stage_completed: called when a pipeline stage finishes execution
 *
 * The virtual function table for the #CrshPipelineObserver interface.
 * Pipeline observers receive notifications as each stage of a pipeline
 * starts and completes, enabling features like execution timing,
 * progress display, or pipeline profiling.
 */
struct _CrshPipelineObserverInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_stage_started)   (CrshPipelineObserver *self,
                                gpointer              pipeline,
                                guint                 stage_index);

    void (*on_stage_completed) (CrshPipelineObserver *self,
                                gpointer              pipeline,
                                guint                 stage_index,
                                gint                  exit_code);
};

/**
 * crsh_pipeline_observer_on_stage_started:
 * @self: a #CrshPipelineObserver
 * @pipeline: the pipeline being executed
 * @stage_index: zero-based index of the stage that started
 *
 * Notifies the observer that a pipeline stage has begun execution.
 */
void crsh_pipeline_observer_on_stage_started (CrshPipelineObserver *self,
                                              gpointer              pipeline,
                                              guint                 stage_index);

/**
 * crsh_pipeline_observer_on_stage_completed:
 * @self: a #CrshPipelineObserver
 * @pipeline: the pipeline being executed
 * @stage_index: zero-based index of the stage that completed
 * @exit_code: the exit code of the completed stage
 *
 * Notifies the observer that a pipeline stage has finished execution
 * with the given @exit_code.
 */
void crsh_pipeline_observer_on_stage_completed (CrshPipelineObserver *self,
                                                gpointer              pipeline,
                                                guint                 stage_index,
                                                gint                  exit_code);

G_END_DECLS

#endif /* CRSH_PIPELINE_OBSERVER_H */

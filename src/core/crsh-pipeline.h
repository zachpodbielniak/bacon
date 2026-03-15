/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline.h - Pipeline execution chain */

#ifndef CRSH_PIPELINE_H
#define CRSH_PIPELINE_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_PIPELINE (crsh_pipeline_get_type())

G_DECLARE_FINAL_TYPE(CrshPipeline, crsh_pipeline, CRSH, PIPELINE, GObject)

/**
 * CrshPipelineOperator:
 * @CRSH_PIPELINE_OP_NONE: No chaining operator (standalone pipeline).
 * @CRSH_PIPELINE_OP_AND: Logical AND (&&) — next pipeline runs only on success.
 * @CRSH_PIPELINE_OP_OR: Logical OR (||) — next pipeline runs only on failure.
 * @CRSH_PIPELINE_OP_SEQ: Sequential (;) — next pipeline always runs.
 *
 * The operator connecting this pipeline to the next in a chain.
 */
typedef enum
{
    CRSH_PIPELINE_OP_NONE = 0,
    CRSH_PIPELINE_OP_AND  = 1,
    CRSH_PIPELINE_OP_OR   = 2,
    CRSH_PIPELINE_OP_SEQ  = 3
} CrshPipelineOperator;

/**
 * crsh_pipeline_new:
 *
 * Creates a new, empty #CrshPipeline.
 *
 * Returns: (transfer full): a new #CrshPipeline
 */
CrshPipeline *crsh_pipeline_new (void);

/**
 * crsh_pipeline_add_stage:
 * @self: a #CrshPipeline
 * @stage: (transfer none): a #CrshPipelineStage to add
 *
 * Appends @stage to this pipeline.  The pipeline takes a reference.
 */
void crsh_pipeline_add_stage (CrshPipeline      *self,
                               CrshPipelineStage *stage);

/**
 * crsh_pipeline_get_stages:
 * @self: a #CrshPipeline
 *
 * Returns the array of pipeline stages.
 *
 * Returns: (transfer none) (element-type CrshPipelineStage): the
 *     stages array
 */
GPtrArray *crsh_pipeline_get_stages (CrshPipeline *self);

/**
 * crsh_pipeline_get_background:
 * @self: a #CrshPipeline
 *
 * Returns whether the pipeline should run in the background.
 *
 * Returns: %TRUE if backgrounded
 */
gboolean crsh_pipeline_get_background (CrshPipeline *self);

/**
 * crsh_pipeline_set_background:
 * @self: a #CrshPipeline
 * @background: %TRUE to run in the background
 *
 * Sets whether this pipeline should run in the background.
 */
void crsh_pipeline_set_background (CrshPipeline *self,
                                     gboolean      background);

/**
 * crsh_pipeline_get_operator:
 * @self: a #CrshPipeline
 *
 * Returns the chaining operator connecting this pipeline to the next.
 *
 * Returns: the #CrshPipelineOperator
 */
CrshPipelineOperator crsh_pipeline_get_operator (CrshPipeline *self);

/**
 * crsh_pipeline_set_operator:
 * @self: a #CrshPipeline
 * @op: the chaining operator
 *
 * Sets the chaining operator for this pipeline.
 */
void crsh_pipeline_set_operator (CrshPipeline         *self,
                                   CrshPipelineOperator  op);

/**
 * crsh_pipeline_execute:
 * @self: a #CrshPipeline
 * @shell: the #CrshShell context
 * @error: return location for a #GError, or %NULL
 *
 * Executes all stages of the pipeline, creating pipe pairs
 * between them.  External commands are forked and exec'd;
 * builtins are called in-process with GIO stream wrappers.
 *
 * Returns: the exit code of the last stage, or -1 on error
 */
gint crsh_pipeline_execute (CrshPipeline  *self,
                              CrshShell     *shell,
                              GError       **error);

/**
 * crsh_pipeline_get_result:
 * @self: a #CrshPipeline
 *
 * Returns the result from the most recent execution.  Only valid
 * after crsh_pipeline_execute() has been called.
 *
 * Returns: (transfer none) (nullable): the #CrshPipelineResult,
 *     or %NULL if the pipeline has not been executed
 */
CrshPipelineResult *crsh_pipeline_get_result (CrshPipeline *self);

G_END_DECLS

#endif /* CRSH_PIPELINE_H */

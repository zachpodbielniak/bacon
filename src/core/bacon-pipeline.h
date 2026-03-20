/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline.h - Pipeline execution chain */

#ifndef BACON_PIPELINE_H
#define BACON_PIPELINE_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_PIPELINE (bacon_pipeline_get_type())

G_DECLARE_FINAL_TYPE(BaconPipeline, bacon_pipeline, BACON, PIPELINE, GObject)

/**
 * BaconPipelineOperator:
 * @BACON_PIPELINE_OP_NONE: No chaining operator (standalone pipeline).
 * @BACON_PIPELINE_OP_AND: Logical AND (&&) — next pipeline runs only on success.
 * @BACON_PIPELINE_OP_OR: Logical OR (||) — next pipeline runs only on failure.
 * @BACON_PIPELINE_OP_SEQ: Sequential (;) — next pipeline always runs.
 *
 * The operator connecting this pipeline to the next in a chain.
 */
typedef enum
{
    BACON_PIPELINE_OP_NONE = 0,
    BACON_PIPELINE_OP_AND  = 1,
    BACON_PIPELINE_OP_OR   = 2,
    BACON_PIPELINE_OP_SEQ  = 3
} BaconPipelineOperator;

/**
 * bacon_pipeline_new:
 *
 * Creates a new, empty #BaconPipeline.
 *
 * Returns: (transfer full): a new #BaconPipeline
 */
BaconPipeline *bacon_pipeline_new (void);

/**
 * bacon_pipeline_add_stage:
 * @self: a #BaconPipeline
 * @stage: (transfer none): a #BaconPipelineStage to add
 *
 * Appends @stage to this pipeline.  The pipeline takes a reference.
 */
void bacon_pipeline_add_stage (BaconPipeline      *self,
                               BaconPipelineStage *stage);

/**
 * bacon_pipeline_get_stages:
 * @self: a #BaconPipeline
 *
 * Returns the array of pipeline stages.
 *
 * Returns: (transfer none) (element-type BaconPipelineStage): the
 *     stages array
 */
GPtrArray *bacon_pipeline_get_stages (BaconPipeline *self);

/**
 * bacon_pipeline_get_background:
 * @self: a #BaconPipeline
 *
 * Returns whether the pipeline should run in the background.
 *
 * Returns: %TRUE if backgrounded
 */
gboolean bacon_pipeline_get_background (BaconPipeline *self);

/**
 * bacon_pipeline_set_background:
 * @self: a #BaconPipeline
 * @background: %TRUE to run in the background
 *
 * Sets whether this pipeline should run in the background.
 */
void bacon_pipeline_set_background (BaconPipeline *self,
                                     gboolean      background);

/**
 * bacon_pipeline_get_negate:
 * @self: a #BaconPipeline
 *
 * Returns whether the pipeline's exit code should be inverted (! prefix).
 *
 * Returns: %TRUE if negated
 */
gboolean bacon_pipeline_get_negate (BaconPipeline *self);

/**
 * bacon_pipeline_set_negate:
 * @self: a #BaconPipeline
 * @negate: %TRUE to invert exit code
 *
 * Sets whether this pipeline's exit code should be inverted.
 */
void bacon_pipeline_set_negate (BaconPipeline *self,
                                 gboolean      negate);

/**
 * bacon_pipeline_get_operator:
 * @self: a #BaconPipeline
 *
 * Returns the chaining operator connecting this pipeline to the next.
 *
 * Returns: the #BaconPipelineOperator
 */
BaconPipelineOperator bacon_pipeline_get_operator (BaconPipeline *self);

/**
 * bacon_pipeline_set_operator:
 * @self: a #BaconPipeline
 * @op: the chaining operator
 *
 * Sets the chaining operator for this pipeline.
 */
void bacon_pipeline_set_operator (BaconPipeline         *self,
                                   BaconPipelineOperator  op);

/**
 * bacon_pipeline_execute:
 * @self: a #BaconPipeline
 * @shell: the #BaconShell context
 * @error: return location for a #GError, or %NULL
 *
 * Executes all stages of the pipeline, creating pipe pairs
 * between them.  External commands are forked and exec'd;
 * builtins are called in-process with GIO stream wrappers.
 *
 * Returns: the exit code of the last stage, or -1 on error
 */
gint bacon_pipeline_execute (BaconPipeline  *self,
                              BaconShell     *shell,
                              GError       **error);

/**
 * bacon_pipeline_get_result:
 * @self: a #BaconPipeline
 *
 * Returns the result from the most recent execution.  Only valid
 * after bacon_pipeline_execute() has been called.
 *
 * Returns: (transfer none) (nullable): the #BaconPipelineResult,
 *     or %NULL if the pipeline has not been executed
 */
BaconPipelineResult *bacon_pipeline_get_result (BaconPipeline *self);

G_END_DECLS

#endif /* BACON_PIPELINE_H */

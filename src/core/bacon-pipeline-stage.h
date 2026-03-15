/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-stage.h - A single command in a pipeline */

#ifndef BACON_PIPELINE_STAGE_H
#define BACON_PIPELINE_STAGE_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_PIPELINE_STAGE (bacon_pipeline_stage_get_type())

G_DECLARE_FINAL_TYPE(BaconPipelineStage, bacon_pipeline_stage, BACON, PIPELINE_STAGE, GObject)

/**
 * bacon_pipeline_stage_new:
 * @argv: (array zero-terminated=1): the argument vector (command + args)
 *
 * Creates a new #BaconPipelineStage with the given argument vector.
 * The strings are copied.
 *
 * Returns: (transfer full): a new #BaconPipelineStage
 */
BaconPipelineStage *bacon_pipeline_stage_new (GPtrArray *argv);

/**
 * bacon_pipeline_stage_add_redirection:
 * @self: a #BaconPipelineStage
 * @redir: (transfer none): a #BaconRedirection to add
 *
 * Adds an I/O redirection to this stage.  The redirection is
 * copied.
 */
void bacon_pipeline_stage_add_redirection (BaconPipelineStage *self,
                                           BaconRedirection   *redir);

/**
 * bacon_pipeline_stage_set_executable:
 * @self: a #BaconPipelineStage
 * @executable: (transfer none): a #BaconExecutable
 *
 * Associates a resolved #BaconExecutable with this stage.
 */
void bacon_pipeline_stage_set_executable (BaconPipelineStage *self,
                                          BaconExecutable    *executable);

/**
 * bacon_pipeline_stage_get_argv:
 * @self: a #BaconPipelineStage
 *
 * Returns the argument vector for this stage.
 *
 * Returns: (transfer none) (element-type utf8): the argument array
 */
GPtrArray *bacon_pipeline_stage_get_argv (BaconPipelineStage *self);

/**
 * bacon_pipeline_stage_get_executable:
 * @self: a #BaconPipelineStage
 *
 * Returns the resolved executable for this stage.
 *
 * Returns: (transfer none) (nullable): the #BaconExecutable, or %NULL
 *     if not yet resolved
 */
BaconExecutable *bacon_pipeline_stage_get_executable (BaconPipelineStage *self);

/**
 * bacon_pipeline_stage_get_redirections:
 * @self: a #BaconPipelineStage
 *
 * Returns the list of I/O redirections for this stage.
 *
 * Returns: (transfer none) (element-type BaconRedirection): the
 *     redirection array
 */
GPtrArray *bacon_pipeline_stage_get_redirections (BaconPipelineStage *self);

G_END_DECLS

#endif /* BACON_PIPELINE_STAGE_H */

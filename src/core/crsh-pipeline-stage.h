/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline-stage.h - A single command in a pipeline */

#ifndef CRSH_PIPELINE_STAGE_H
#define CRSH_PIPELINE_STAGE_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_PIPELINE_STAGE (crsh_pipeline_stage_get_type())

G_DECLARE_FINAL_TYPE(CrshPipelineStage, crsh_pipeline_stage, CRSH, PIPELINE_STAGE, GObject)

/**
 * crsh_pipeline_stage_new:
 * @argv: (array zero-terminated=1): the argument vector (command + args)
 *
 * Creates a new #CrshPipelineStage with the given argument vector.
 * The strings are copied.
 *
 * Returns: (transfer full): a new #CrshPipelineStage
 */
CrshPipelineStage *crsh_pipeline_stage_new (GPtrArray *argv);

/**
 * crsh_pipeline_stage_add_redirection:
 * @self: a #CrshPipelineStage
 * @redir: (transfer none): a #CrshRedirection to add
 *
 * Adds an I/O redirection to this stage.  The redirection is
 * copied.
 */
void crsh_pipeline_stage_add_redirection (CrshPipelineStage *self,
                                           CrshRedirection   *redir);

/**
 * crsh_pipeline_stage_set_executable:
 * @self: a #CrshPipelineStage
 * @executable: (transfer none): a #CrshExecutable
 *
 * Associates a resolved #CrshExecutable with this stage.
 */
void crsh_pipeline_stage_set_executable (CrshPipelineStage *self,
                                          CrshExecutable    *executable);

/**
 * crsh_pipeline_stage_get_argv:
 * @self: a #CrshPipelineStage
 *
 * Returns the argument vector for this stage.
 *
 * Returns: (transfer none) (element-type utf8): the argument array
 */
GPtrArray *crsh_pipeline_stage_get_argv (CrshPipelineStage *self);

/**
 * crsh_pipeline_stage_get_executable:
 * @self: a #CrshPipelineStage
 *
 * Returns the resolved executable for this stage.
 *
 * Returns: (transfer none) (nullable): the #CrshExecutable, or %NULL
 *     if not yet resolved
 */
CrshExecutable *crsh_pipeline_stage_get_executable (CrshPipelineStage *self);

/**
 * crsh_pipeline_stage_get_redirections:
 * @self: a #CrshPipelineStage
 *
 * Returns the list of I/O redirections for this stage.
 *
 * Returns: (transfer none) (element-type CrshRedirection): the
 *     redirection array
 */
GPtrArray *crsh_pipeline_stage_get_redirections (CrshPipelineStage *self);

G_END_DECLS

#endif /* CRSH_PIPELINE_STAGE_H */

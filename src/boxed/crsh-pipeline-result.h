/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline-result.h - Pipeline execution result boxed type */

#ifndef CRSH_PIPELINE_RESULT_H
#define CRSH_PIPELINE_RESULT_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_PIPELINE_RESULT (crsh_pipeline_result_get_type())

GType crsh_pipeline_result_get_type (void) G_GNUC_CONST;

/**
 * CrshPipelineResult:
 *
 * The result of executing a shell pipeline. Contains the exit code
 * of each stage, optionally captured stdout/stderr, wall-clock
 * elapsed time in microseconds, and a convenience success flag.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _CrshPipelineResult
{
    GArray   *exit_codes;       /* GArray of gint, one per pipeline stage */
    gchar    *captured_output;  /* captured stdout, or NULL */
    gchar    *captured_error;   /* captured stderr, or NULL */
    gint64    elapsed_us;       /* wall-clock time in microseconds */
    gboolean  success;          /* TRUE if all stages exited 0 (or pipefail) */
};

/**
 * crsh_pipeline_result_new:
 * @exit_codes: (element-type gint) (transfer none): array of exit codes
 * @captured_output: (nullable): captured stdout text
 * @captured_error: (nullable): captured stderr text
 * @elapsed_us: elapsed wall-clock time in microseconds
 * @success: whether the pipeline succeeded
 *
 * Creates a new #CrshPipelineResult. The @exit_codes array and
 * strings are copied.
 *
 * Returns: (transfer full): a newly allocated #CrshPipelineResult.
 *     Free with crsh_pipeline_result_free().
 */
CrshPipelineResult *crsh_pipeline_result_new (GArray       *exit_codes,
                                               const gchar  *captured_output,
                                               const gchar  *captured_error,
                                               gint64        elapsed_us,
                                               gboolean      success);

/**
 * crsh_pipeline_result_copy:
 * @result: a #CrshPipelineResult
 *
 * Creates a deep copy of @result.
 *
 * Returns: (transfer full): a newly allocated copy of @result.
 *     Free with crsh_pipeline_result_free().
 */
CrshPipelineResult *crsh_pipeline_result_copy (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_free:
 * @result: (nullable): a #CrshPipelineResult, or %NULL
 *
 * Frees all resources associated with @result. If @result is %NULL,
 * this function does nothing.
 */
void crsh_pipeline_result_free (CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_exit_codes:
 * @result: a #CrshPipelineResult
 *
 * Returns: (element-type gint) (transfer none): the array of exit codes,
 *     one per pipeline stage
 */
GArray *crsh_pipeline_result_get_exit_codes (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_exit_code:
 * @result: a #CrshPipelineResult
 *
 * Convenience accessor that returns the exit code of the last
 * pipeline stage, which is the traditional shell $? value.
 *
 * Returns: the last stage's exit code, or -1 if no stages
 */
gint crsh_pipeline_result_get_exit_code (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_captured_output:
 * @result: a #CrshPipelineResult
 *
 * Returns: (transfer none) (nullable): the captured stdout, or %NULL
 */
const gchar *crsh_pipeline_result_get_captured_output (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_captured_error:
 * @result: a #CrshPipelineResult
 *
 * Returns: (transfer none) (nullable): the captured stderr, or %NULL
 */
const gchar *crsh_pipeline_result_get_captured_error (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_elapsed_us:
 * @result: a #CrshPipelineResult
 *
 * Returns: the elapsed wall-clock time in microseconds
 */
gint64 crsh_pipeline_result_get_elapsed_us (const CrshPipelineResult *result);

/**
 * crsh_pipeline_result_get_success:
 * @result: a #CrshPipelineResult
 *
 * Returns: %TRUE if the pipeline succeeded
 */
gboolean crsh_pipeline_result_get_success (const CrshPipelineResult *result);

G_END_DECLS

#endif /* CRSH_PIPELINE_RESULT_H */

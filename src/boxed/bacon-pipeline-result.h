/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-result.h - Pipeline execution result boxed type */

#ifndef BACON_PIPELINE_RESULT_H
#define BACON_PIPELINE_RESULT_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_PIPELINE_RESULT (bacon_pipeline_result_get_type())

GType bacon_pipeline_result_get_type (void) G_GNUC_CONST;

/**
 * BaconPipelineResult:
 *
 * The result of executing a shell pipeline. Contains the exit code
 * of each stage, optionally captured stdout/stderr, wall-clock
 * elapsed time in microseconds, and a convenience success flag.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconPipelineResult
{
    GArray   *exit_codes;       /* GArray of gint, one per pipeline stage */
    gchar    *captured_output;  /* captured stdout, or NULL */
    gchar    *captured_error;   /* captured stderr, or NULL */
    gint64    elapsed_us;       /* wall-clock time in microseconds */
    gboolean  success;          /* TRUE if all stages exited 0 (or pipefail) */
};

/**
 * bacon_pipeline_result_new:
 * @exit_codes: (element-type gint) (transfer none): array of exit codes
 * @captured_output: (nullable): captured stdout text
 * @captured_error: (nullable): captured stderr text
 * @elapsed_us: elapsed wall-clock time in microseconds
 * @success: whether the pipeline succeeded
 *
 * Creates a new #BaconPipelineResult. The @exit_codes array and
 * strings are copied.
 *
 * Returns: (transfer full): a newly allocated #BaconPipelineResult.
 *     Free with bacon_pipeline_result_free().
 */
BaconPipelineResult *bacon_pipeline_result_new (GArray       *exit_codes,
                                               const gchar  *captured_output,
                                               const gchar  *captured_error,
                                               gint64        elapsed_us,
                                               gboolean      success);

/**
 * bacon_pipeline_result_copy:
 * @result: a #BaconPipelineResult
 *
 * Creates a deep copy of @result.
 *
 * Returns: (transfer full): a newly allocated copy of @result.
 *     Free with bacon_pipeline_result_free().
 */
BaconPipelineResult *bacon_pipeline_result_copy (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_free:
 * @result: (nullable): a #BaconPipelineResult, or %NULL
 *
 * Frees all resources associated with @result. If @result is %NULL,
 * this function does nothing.
 */
void bacon_pipeline_result_free (BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_exit_codes:
 * @result: a #BaconPipelineResult
 *
 * Returns: (element-type gint) (transfer none): the array of exit codes,
 *     one per pipeline stage
 */
GArray *bacon_pipeline_result_get_exit_codes (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_exit_code:
 * @result: a #BaconPipelineResult
 *
 * Convenience accessor that returns the exit code of the last
 * pipeline stage, which is the traditional shell $? value.
 *
 * Returns: the last stage's exit code, or -1 if no stages
 */
gint bacon_pipeline_result_get_exit_code (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_captured_output:
 * @result: a #BaconPipelineResult
 *
 * Returns: (transfer none) (nullable): the captured stdout, or %NULL
 */
const gchar *bacon_pipeline_result_get_captured_output (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_captured_error:
 * @result: a #BaconPipelineResult
 *
 * Returns: (transfer none) (nullable): the captured stderr, or %NULL
 */
const gchar *bacon_pipeline_result_get_captured_error (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_elapsed_us:
 * @result: a #BaconPipelineResult
 *
 * Returns: the elapsed wall-clock time in microseconds
 */
gint64 bacon_pipeline_result_get_elapsed_us (const BaconPipelineResult *result);

/**
 * bacon_pipeline_result_get_success:
 * @result: a #BaconPipelineResult
 *
 * Returns: %TRUE if the pipeline succeeded
 */
gboolean bacon_pipeline_result_get_success (const BaconPipelineResult *result);

G_END_DECLS

#endif /* BACON_PIPELINE_RESULT_H */

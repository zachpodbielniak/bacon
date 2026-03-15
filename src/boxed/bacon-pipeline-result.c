/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-result.c - Pipeline execution result boxed type implementation */

#define BACON_COMPILATION
#include "bacon-pipeline-result.h"

/**
 * SECTION:bacon-pipeline-result
 * @title: BaconPipelineResult
 * @short_description: Result of a pipeline execution
 *
 * #BaconPipelineResult captures the outcome of executing a shell
 * pipeline: per-stage exit codes, optionally captured output and
 * error streams, elapsed time, and an overall success flag.
 */

G_DEFINE_BOXED_TYPE(BaconPipelineResult, bacon_pipeline_result,
                    bacon_pipeline_result_copy, bacon_pipeline_result_free)

BaconPipelineResult *
bacon_pipeline_result_new(GArray       *exit_codes,
                         const gchar  *captured_output,
                         const gchar  *captured_error,
                         gint64        elapsed_us,
                         gboolean      success)
{
    BaconPipelineResult *result;

    result = g_slice_new0(BaconPipelineResult);

    if (exit_codes != NULL)
    {
        result->exit_codes = g_array_sized_new(FALSE, TRUE,
                                                sizeof(gint),
                                                exit_codes->len);
        g_array_append_vals(result->exit_codes,
                            exit_codes->data,
                            exit_codes->len);
    }
    else
    {
        result->exit_codes = g_array_new(FALSE, TRUE, sizeof(gint));
    }

    result->captured_output = g_strdup(captured_output);
    result->captured_error  = g_strdup(captured_error);
    result->elapsed_us      = elapsed_us;
    result->success         = success;

    return result;
}

BaconPipelineResult *
bacon_pipeline_result_copy(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return bacon_pipeline_result_new(result->exit_codes,
                                    result->captured_output,
                                    result->captured_error,
                                    result->elapsed_us,
                                    result->success);
}

void
bacon_pipeline_result_free(BaconPipelineResult *result)
{
    if (result == NULL)
        return;

    if (result->exit_codes != NULL)
        g_array_unref(result->exit_codes);

    g_free(result->captured_output);
    g_free(result->captured_error);
    g_slice_free(BaconPipelineResult, result);
}

GArray *
bacon_pipeline_result_get_exit_codes(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->exit_codes;
}

gint
bacon_pipeline_result_get_exit_code(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, -1);

    if (result->exit_codes == NULL || result->exit_codes->len == 0)
        return -1;

    return g_array_index(result->exit_codes, gint,
                         result->exit_codes->len - 1);
}

const gchar *
bacon_pipeline_result_get_captured_output(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->captured_output;
}

const gchar *
bacon_pipeline_result_get_captured_error(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->captured_error;
}

gint64
bacon_pipeline_result_get_elapsed_us(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, 0);

    return result->elapsed_us;
}

gboolean
bacon_pipeline_result_get_success(const BaconPipelineResult *result)
{
    g_return_val_if_fail(result != NULL, FALSE);

    return result->success;
}

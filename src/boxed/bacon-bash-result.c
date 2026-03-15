/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bash-result.c - Bash evaluation result boxed type implementation */

#define BACON_COMPILATION
#include "bacon-bash-result.h"

/**
 * SECTION:bacon-bash-result
 * @title: BaconBashResult
 * @short_description: Result of a bash fallback evaluation
 *
 * #BaconBashResult captures the output of evaluating a command
 * through the bash fallback path, providing access to stdout,
 * stderr, and the exit code.
 */

G_DEFINE_BOXED_TYPE(BaconBashResult, bacon_bash_result,
                    bacon_bash_result_copy, bacon_bash_result_free)

BaconBashResult *
bacon_bash_result_new(const gchar *stdout_text,
                     const gchar *stderr_text,
                     gint         exit_code)
{
    BaconBashResult *result;

    result = g_slice_new0(BaconBashResult);
    result->stdout_text = g_strdup(stdout_text);
    result->stderr_text = g_strdup(stderr_text);
    result->exit_code   = exit_code;

    return result;
}

BaconBashResult *
bacon_bash_result_copy(const BaconBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return bacon_bash_result_new(result->stdout_text,
                                result->stderr_text,
                                result->exit_code);
}

void
bacon_bash_result_free(BaconBashResult *result)
{
    if (result == NULL)
        return;

    g_free(result->stdout_text);
    g_free(result->stderr_text);
    g_slice_free(BaconBashResult, result);
}

const gchar *
bacon_bash_result_get_stdout_text(const BaconBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->stdout_text;
}

const gchar *
bacon_bash_result_get_stderr_text(const BaconBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->stderr_text;
}

gint
bacon_bash_result_get_exit_code(const BaconBashResult *result)
{
    g_return_val_if_fail(result != NULL, -1);

    return result->exit_code;
}

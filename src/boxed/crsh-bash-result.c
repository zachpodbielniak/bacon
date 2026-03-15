/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-bash-result.c - Bash evaluation result boxed type implementation */

#define CRSH_COMPILATION
#include "crsh-bash-result.h"

/**
 * SECTION:crsh-bash-result
 * @title: CrshBashResult
 * @short_description: Result of a bash fallback evaluation
 *
 * #CrshBashResult captures the output of evaluating a command
 * through the bash fallback path, providing access to stdout,
 * stderr, and the exit code.
 */

G_DEFINE_BOXED_TYPE(CrshBashResult, crsh_bash_result,
                    crsh_bash_result_copy, crsh_bash_result_free)

CrshBashResult *
crsh_bash_result_new(const gchar *stdout_text,
                     const gchar *stderr_text,
                     gint         exit_code)
{
    CrshBashResult *result;

    result = g_slice_new0(CrshBashResult);
    result->stdout_text = g_strdup(stdout_text);
    result->stderr_text = g_strdup(stderr_text);
    result->exit_code   = exit_code;

    return result;
}

CrshBashResult *
crsh_bash_result_copy(const CrshBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return crsh_bash_result_new(result->stdout_text,
                                result->stderr_text,
                                result->exit_code);
}

void
crsh_bash_result_free(CrshBashResult *result)
{
    if (result == NULL)
        return;

    g_free(result->stdout_text);
    g_free(result->stderr_text);
    g_slice_free(CrshBashResult, result);
}

const gchar *
crsh_bash_result_get_stdout_text(const CrshBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->stdout_text;
}

const gchar *
crsh_bash_result_get_stderr_text(const CrshBashResult *result)
{
    g_return_val_if_fail(result != NULL, NULL);

    return result->stderr_text;
}

gint
crsh_bash_result_get_exit_code(const CrshBashResult *result)
{
    g_return_val_if_fail(result != NULL, -1);

    return result->exit_code;
}

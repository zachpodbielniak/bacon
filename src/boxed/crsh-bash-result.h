/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-bash-result.h - Bash evaluation result boxed type */

#ifndef CRSH_BASH_RESULT_H
#define CRSH_BASH_RESULT_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_BASH_RESULT (crsh_bash_result_get_type())

GType crsh_bash_result_get_type (void) G_GNUC_CONST;

/**
 * CrshBashResult:
 *
 * The result of evaluating a command via the bash fallback path.
 * Captures stdout, stderr, and the exit code from the bash process.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _CrshBashResult
{
    gchar *stdout_text;
    gchar *stderr_text;
    gint   exit_code;
};

/**
 * crsh_bash_result_new:
 * @stdout_text: (nullable): captured stdout from bash
 * @stderr_text: (nullable): captured stderr from bash
 * @exit_code: the bash process exit code
 *
 * Creates a new #CrshBashResult. Strings are copied.
 *
 * Returns: (transfer full): a newly allocated #CrshBashResult.
 *     Free with crsh_bash_result_free().
 */
CrshBashResult *crsh_bash_result_new (const gchar *stdout_text,
                                       const gchar *stderr_text,
                                       gint         exit_code);

/**
 * crsh_bash_result_copy:
 * @result: a #CrshBashResult
 *
 * Creates a deep copy of @result.
 *
 * Returns: (transfer full): a newly allocated copy of @result.
 *     Free with crsh_bash_result_free().
 */
CrshBashResult *crsh_bash_result_copy (const CrshBashResult *result);

/**
 * crsh_bash_result_free:
 * @result: (nullable): a #CrshBashResult, or %NULL
 *
 * Frees all resources associated with @result. If @result is %NULL,
 * this function does nothing.
 */
void crsh_bash_result_free (CrshBashResult *result);

/**
 * crsh_bash_result_get_stdout_text:
 * @result: a #CrshBashResult
 *
 * Returns: (transfer none) (nullable): the captured stdout text
 */
const gchar *crsh_bash_result_get_stdout_text (const CrshBashResult *result);

/**
 * crsh_bash_result_get_stderr_text:
 * @result: a #CrshBashResult
 *
 * Returns: (transfer none) (nullable): the captured stderr text
 */
const gchar *crsh_bash_result_get_stderr_text (const CrshBashResult *result);

/**
 * crsh_bash_result_get_exit_code:
 * @result: a #CrshBashResult
 *
 * Returns: the exit code from the bash process
 */
gint crsh_bash_result_get_exit_code (const CrshBashResult *result);

G_END_DECLS

#endif /* CRSH_BASH_RESULT_H */

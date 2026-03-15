/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bash-result.h - Bash evaluation result boxed type */

#ifndef BACON_BASH_RESULT_H
#define BACON_BASH_RESULT_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_BASH_RESULT (bacon_bash_result_get_type())

GType bacon_bash_result_get_type (void) G_GNUC_CONST;

/**
 * BaconBashResult:
 *
 * The result of evaluating a command via the bash fallback path.
 * Captures stdout, stderr, and the exit code from the bash process.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconBashResult
{
    gchar *stdout_text;
    gchar *stderr_text;
    gint   exit_code;
};

/**
 * bacon_bash_result_new:
 * @stdout_text: (nullable): captured stdout from bash
 * @stderr_text: (nullable): captured stderr from bash
 * @exit_code: the bash process exit code
 *
 * Creates a new #BaconBashResult. Strings are copied.
 *
 * Returns: (transfer full): a newly allocated #BaconBashResult.
 *     Free with bacon_bash_result_free().
 */
BaconBashResult *bacon_bash_result_new (const gchar *stdout_text,
                                       const gchar *stderr_text,
                                       gint         exit_code);

/**
 * bacon_bash_result_copy:
 * @result: a #BaconBashResult
 *
 * Creates a deep copy of @result.
 *
 * Returns: (transfer full): a newly allocated copy of @result.
 *     Free with bacon_bash_result_free().
 */
BaconBashResult *bacon_bash_result_copy (const BaconBashResult *result);

/**
 * bacon_bash_result_free:
 * @result: (nullable): a #BaconBashResult, or %NULL
 *
 * Frees all resources associated with @result. If @result is %NULL,
 * this function does nothing.
 */
void bacon_bash_result_free (BaconBashResult *result);

/**
 * bacon_bash_result_get_stdout_text:
 * @result: a #BaconBashResult
 *
 * Returns: (transfer none) (nullable): the captured stdout text
 */
const gchar *bacon_bash_result_get_stdout_text (const BaconBashResult *result);

/**
 * bacon_bash_result_get_stderr_text:
 * @result: a #BaconBashResult
 *
 * Returns: (transfer none) (nullable): the captured stderr text
 */
const gchar *bacon_bash_result_get_stderr_text (const BaconBashResult *result);

/**
 * bacon_bash_result_get_exit_code:
 * @result: a #BaconBashResult
 *
 * Returns: the exit code from the bash process
 */
gint bacon_bash_result_get_exit_code (const BaconBashResult *result);

G_END_DECLS

#endif /* BACON_BASH_RESULT_H */

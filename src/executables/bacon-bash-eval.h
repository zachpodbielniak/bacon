/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bash-eval.h - bash() helper for running bash commands */

#ifndef BACON_BASH_EVAL_H
#define BACON_BASH_EVAL_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_BASH_EVAL (bacon_bash_eval_get_type())

G_DECLARE_FINAL_TYPE(BaconBashEval, bacon_bash_eval, BACON, BASH_EVAL, GObject)

/**
 * bacon_bash_eval_new:
 * @command: the bash command string to execute
 *
 * Creates a new #BaconBashEval wrapping the given command.
 *
 * Returns: (transfer full): a new #BaconBashEval
 */
BaconBashEval *bacon_bash_eval_new (const gchar *command);

/**
 * bacon_bash_eval_get_command:
 * @self: a #BaconBashEval
 *
 * Returns: (transfer none): the command string
 */
const gchar *bacon_bash_eval_get_command (BaconBashEval *self);

/* --- Static convenience functions --- */

/**
 * bacon_bash:
 * @command: a bash command string
 *
 * Runs a bash command synchronously and captures all output.
 * Uses the #BaconBashResult boxed type from boxed/bacon-bash-result.h.
 *
 * Returns: (transfer full): a #BaconBashResult.
 *     Free with bacon_bash_result_free().
 */
BaconBashResult *bacon_bash (const gchar *command);

/**
 * bacon_bash_output:
 * @command: a bash command string
 *
 * Runs a bash command and returns trimmed stdout.
 *
 * Returns: (transfer full): the trimmed stdout output.
 *     Free with g_free().
 */
gchar *bacon_bash_output (const gchar *command);

/**
 * bacon_bash_status:
 * @command: a bash command string
 *
 * Runs a bash command and returns just the exit code.
 *
 * Returns: the exit code
 */
gint bacon_bash_status (const gchar *command);

G_END_DECLS

#endif /* BACON_BASH_EVAL_H */

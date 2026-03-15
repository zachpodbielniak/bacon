/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-bash-eval.h - bash() helper for running bash commands */

#ifndef CRSH_BASH_EVAL_H
#define CRSH_BASH_EVAL_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_BASH_EVAL (crsh_bash_eval_get_type())

G_DECLARE_FINAL_TYPE(CrshBashEval, crsh_bash_eval, CRSH, BASH_EVAL, GObject)

/**
 * crsh_bash_eval_new:
 * @command: the bash command string to execute
 *
 * Creates a new #CrshBashEval wrapping the given command.
 *
 * Returns: (transfer full): a new #CrshBashEval
 */
CrshBashEval *crsh_bash_eval_new (const gchar *command);

/**
 * crsh_bash_eval_get_command:
 * @self: a #CrshBashEval
 *
 * Returns: (transfer none): the command string
 */
const gchar *crsh_bash_eval_get_command (CrshBashEval *self);

/* --- Static convenience functions --- */

/**
 * crsh_bash:
 * @command: a bash command string
 *
 * Runs a bash command synchronously and captures all output.
 * Uses the #CrshBashResult boxed type from boxed/crsh-bash-result.h.
 *
 * Returns: (transfer full): a #CrshBashResult.
 *     Free with crsh_bash_result_free().
 */
CrshBashResult *crsh_bash (const gchar *command);

/**
 * crsh_bash_output:
 * @command: a bash command string
 *
 * Runs a bash command and returns trimmed stdout.
 *
 * Returns: (transfer full): the trimmed stdout output.
 *     Free with g_free().
 */
gchar *crsh_bash_output (const gchar *command);

/**
 * crsh_bash_status:
 * @command: a bash command string
 *
 * Runs a bash command and returns just the exit code.
 *
 * Returns: the exit code
 */
gint crsh_bash_status (const gchar *command);

G_END_DECLS

#endif /* CRSH_BASH_EVAL_H */

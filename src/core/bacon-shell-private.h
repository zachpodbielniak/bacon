/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_SHELL_PRIVATE_H
#define BACON_SHELL_PRIVATE_H

#include "bacon-shell.h"

G_BEGIN_DECLS

/*
 * What the parser, the pipeline and the builtins need of the shell and an
 * embedder does not.
 */

/* Runs text nobody typed at the prompt: "!" is an ordinary character. */
G_GNUC_INTERNAL gint bacon_shell_run_script (BaconShell  *self,
                                             const gchar *text);

G_GNUC_INTERNAL gint bacon_shell_call_function (BaconShell *self,
                                                GPtrArray  *argv);

G_GNUC_INTERNAL gboolean bacon_shell_remove_function (BaconShell  *self,
                                                      const gchar *name);

/* The status of the last $( ) of a command, which is the status of the
 * command when nothing else in it runs. */
G_GNUC_INTERNAL void bacon_shell_set_substitution_status (BaconShell *self,
                                                          gint        status);

/* An expansion that failed: the command it is in must not run. */
G_GNUC_INTERNAL void bacon_shell_report_expansion_error (BaconShell  *self,
                                                         const gchar *parameter,
                                                         const gchar *message,
                                                         gint         status);

/* One in an expression.  As in bash it gives up the line and not the shell. */
G_GNUC_INTERNAL void bacon_shell_report_arithmetic_error (BaconShell  *self,
                                                          const gchar *expression,
                                                          const gchar *message);

/* Whether what is being expanded has had one. */
G_GNUC_INTERNAL gboolean bacon_shell_has_expansion_error (BaconShell *self);

/* Runs the text of `eval`: an error that gives up a line gives up one of
 * this text, and what comes after the eval runs. */
G_GNUC_INTERNAL gint bacon_shell_run_eval (BaconShell  *self,
                                           const gchar *text);

/* Takes over what a redirection saved, for `exec` without a command. */
G_GNUC_INTERNAL void bacon_shell_keep_redirections (BaconShell *self,
                                                    int        *saved_fds,
                                                    guint       n_saved);

/*
 * Reads an argument of declare, export and the like: NAME, NAME=value or
 * NAME+=value.  @value is what the variable is to have, or NULL for a NAME.
 * Returns: FALSE when an integer was given no expression, which was reported
 */
G_GNUC_INTERNAL gboolean bacon_shell_read_assignment (BaconShell   *self,
                                                      const gchar  *word,
                                                      gchar       **name,
                                                      gchar       **value);

/* In bacon-parser.c. */
/* The value of @text, in which nothing is expanded: it may be data.
 * Returns: NULL, or what is wrong with it */
G_GNUC_INTERNAL const gchar *bacon_parser_eval_integer (const gchar      *text,
                                                        BaconEnvironment *env,
                                                        long long        *value);
G_GNUC_INTERNAL const gchar *bacon_parser_get_home (BaconParser *self);
G_GNUC_INTERNAL gchar *bacon_parser_decode_ansi_c (const gchar *text);

/* Whether the commands being registered are the ones bacon itself has. */
G_GNUC_INTERNAL void bacon_shell_set_registering_defaults (BaconShell *self,
                                                           gboolean    registering);

/*
 * Starts @text in a copy of the shell, whose flags are those of @self without
 * @without, with @input and @output (or -1) as its standard input and output.
 * It closes @peer, the other end of their pipe.
 * Returns: the process, or -1
 */
G_GNUC_INTERNAL GPid bacon_shell_start_script (BaconShell  *self,
                                               const gchar *text,
                                               BaconFlags   without,
                                               int          input,
                                               int          output,
                                               int          peer);

/* Called in a child that goes on as a copy of the shell. */
G_GNUC_INTERNAL void bacon_shell_enter_child (BaconShell *self);

G_END_DECLS

#endif /* BACON_SHELL_PRIVATE_H */

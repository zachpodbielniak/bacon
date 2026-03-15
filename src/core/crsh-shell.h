/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-shell.h - Top-level shell object */

#ifndef CRSH_SHELL_H
#define CRSH_SHELL_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_SHELL (crsh_shell_get_type())

G_DECLARE_FINAL_TYPE(CrshShell, crsh_shell, CRSH, SHELL, GObject)

/**
 * crsh_shell_new:
 * @flags: initial #CrshFlags controlling shell behavior
 *
 * Creates a new #CrshShell with the given flags.  All sub-objects
 * (environment, history, job manager, module manager, parser, config)
 * are created automatically.
 *
 * Returns: (transfer full): a new #CrshShell
 */
CrshShell *crsh_shell_new (CrshFlags flags);

/**
 * crsh_shell_run:
 * @self: a #CrshShell
 *
 * Enters the main read-eval-print loop.  This method blocks until
 * the shell exits (via crsh_shell_quit(), EOF, or "exit" builtin).
 * Uses readline for interactive input.
 */
void crsh_shell_run (CrshShell *self);

/**
 * crsh_shell_execute_line:
 * @self: a #CrshShell
 * @text: a command line to execute
 *
 * Parses and executes a single command line.  This is the entry
 * point for both interactive and scripted execution.
 *
 * Returns: the exit code of the last command
 */
gint crsh_shell_execute_line (CrshShell   *self,
                                const gchar *text);

/**
 * crsh_shell_register_builtin:
 * @self: a #CrshShell
 * @name: the builtin command name
 * @command: (transfer none): a #CrshCommand implementing the builtin
 *
 * Registers a builtin command with the shell.  If a builtin with
 * the same name already exists it is replaced.
 */
void crsh_shell_register_builtin (CrshShell   *self,
                                    const gchar *name,
                                    CrshCommand *command);

/**
 * crsh_shell_lookup_command:
 * @self: a #CrshShell
 * @name: the command name to look up
 *
 * Resolves @name by searching builtins, then shell functions, then
 * the PATH.  Returns the first matching #CrshExecutable.
 *
 * Returns: (transfer full) (nullable): a #CrshExecutable, or %NULL
 *     if the command was not found.  The caller owns the reference.
 */
CrshExecutable *crsh_shell_lookup_command (CrshShell   *self,
                                             const gchar *name);

/**
 * crsh_shell_get_alias:
 * @self: a #CrshShell
 * @name: the alias name
 *
 * Retrieves the expansion for alias @name.
 *
 * Returns: (transfer none) (nullable): the alias value, or %NULL
 */
const gchar *crsh_shell_get_alias (CrshShell   *self,
                                     const gchar *name);

/**
 * crsh_shell_set_alias:
 * @self: a #CrshShell
 * @name: the alias name
 * @value: the alias expansion text
 *
 * Defines or replaces an alias.
 */
void crsh_shell_set_alias (CrshShell   *self,
                             const gchar *name,
                             const gchar *value);

/**
 * crsh_shell_remove_alias:
 * @self: a #CrshShell
 * @name: the alias name to remove
 *
 * Removes the alias @name.
 */
void crsh_shell_remove_alias (CrshShell   *self,
                                const gchar *name);

/**
 * crsh_shell_source_file:
 * @self: a #CrshShell
 * @path: path to the file to source
 * @error: return location for a #GError, or %NULL
 *
 * Reads and executes each line of the file at @path in the current
 * shell context (equivalent to ". path").
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean crsh_shell_source_file (CrshShell    *self,
                                   const gchar  *path,
                                   GError      **error);

/**
 * crsh_shell_get_environment:
 * @self: a #CrshShell
 *
 * Returns the shell's environment.
 *
 * Returns: (transfer none): the #CrshEnvironment
 */
CrshEnvironment *crsh_shell_get_environment (CrshShell *self);

/**
 * crsh_shell_get_history:
 * @self: a #CrshShell
 *
 * Returns the shell's command history.
 *
 * Returns: (transfer none): the #CrshHistory
 */
CrshHistory *crsh_shell_get_history (CrshShell *self);

/**
 * crsh_shell_get_job_manager:
 * @self: a #CrshShell
 *
 * Returns the shell's job manager.
 *
 * Returns: (transfer none): the #CrshJobManager
 */
CrshJobManager *crsh_shell_get_job_manager (CrshShell *self);

/**
 * crsh_shell_get_module_manager:
 * @self: a #CrshShell
 *
 * Returns the shell's module manager.
 *
 * Returns: (transfer none) (nullable): the #CrshModuleManager
 */
CrshModuleManager *crsh_shell_get_module_manager (CrshShell *self);

/**
 * crsh_shell_get_config:
 * @self: a #CrshShell
 *
 * Returns the shell's configuration.
 *
 * Returns: (transfer none): the #CrshConfig
 */
CrshConfig *crsh_shell_get_config (CrshShell *self);

/**
 * crsh_shell_get_flags:
 * @self: a #CrshShell
 *
 * Returns the current shell flags.
 *
 * Returns: the #CrshFlags
 */
CrshFlags crsh_shell_get_flags (CrshShell *self);

/**
 * crsh_shell_set_flags:
 * @self: a #CrshShell
 * @flags: the new flags
 *
 * Sets the shell flags.
 */
void crsh_shell_set_flags (CrshShell *self,
                             CrshFlags  flags);

/**
 * crsh_shell_get_last_exit_code:
 * @self: a #CrshShell
 *
 * Returns the exit code of the last executed command ($?).
 *
 * Returns: the exit code
 */
gint crsh_shell_get_last_exit_code (CrshShell *self);

/**
 * crsh_shell_set_last_exit_code:
 * @self: a #CrshShell
 * @code: the exit code
 *
 * Sets the last exit code.
 */
void crsh_shell_set_last_exit_code (CrshShell *self,
                                      gint       code);

/**
 * crsh_shell_quit:
 * @self: a #CrshShell
 *
 * Signals the shell to exit its main loop.
 */
void crsh_shell_quit (CrshShell *self);

G_END_DECLS

#endif /* CRSH_SHELL_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-shell.h - Top-level shell object */

#ifndef BACON_SHELL_H
#define BACON_SHELL_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_SHELL (bacon_shell_get_type())

G_DECLARE_FINAL_TYPE(BaconShell, bacon_shell, BACON, SHELL, GObject)

/**
 * bacon_shell_new:
 * @flags: initial #BaconFlags controlling shell behavior
 *
 * Creates a new #BaconShell with the given flags.  All sub-objects
 * (environment, history, job manager, module manager, parser, config)
 * are created automatically.
 *
 * Terminal job control requires an interactive shell (or monitor mode),
 * foreground terminal ownership, and SIGTTOU ignored by the caller.
 * Setting %BACON_FLAG_INTERACTIVE alone does not change signal handlers
 * or authorize taking a terminal from an embedding application.
 *
 * Returns: (transfer full): a new #BaconShell
 */
BaconShell *bacon_shell_new (BaconFlags flags);

/**
 * bacon_shell_run:
 * @self: a #BaconShell
 *
 * Enters the main read-eval-print loop.  This method blocks until
 * the shell exits (via bacon_shell_quit(), EOF, or "exit" builtin).
 * Uses readline for interactive input.
 */
void bacon_shell_run (BaconShell *self);

/**
 * bacon_shell_dispatch_pending_signals:
 * @self: a #BaconShell
 *
 * Drains any Unix signals queued by the module-signal self-pipe and
 * forwards each to the module manager's #BaconSignalHandler chain.
 * Safe to call only from normal (non-signal) context; the interactive
 * REPL invokes it from the readline event hook.  Tests may call it to
 * exercise signal dispatch without raising a real signal.
 */
void bacon_shell_dispatch_pending_signals (BaconShell *self);

/**
 * bacon_shell_execute_line:
 * @self: a #BaconShell
 * @text: a command line to execute
 *
 * Parses and executes a single command line.  This is the entry
 * point for both interactive and scripted execution.
 *
 * In a shell with %BACON_FLAG_INTERACTIVE and %BACON_FLAG_HISTEXPAND, which
 * comes with it, @text is taken as typed and "!" recalls history in it.
 *
 * Returns: the exit code of the last command
 */
gint bacon_shell_execute_line (BaconShell   *self,
                                const gchar *text);

/**
 * bacon_shell_set_program:
 * @path: (nullable): the path of a bacon executable, or %NULL to look for one
 *
 * Says which program runs a copy of a shell.  In a process with more than
 * one thread a copy, such as that for `$( )` or for a loop in a pipeline, is
 * not a mere fork: another thread may have held a lock at that moment, which
 * nobody releases in the child.  The bacon program is started instead and
 * handed the state of the shell.
 *
 * By default the program beside the library, the installed one and the one on
 * the PATH of the process are tried.  One that is not of a fitting version is
 * not used.  This is for all the shells of the process.
 */
void bacon_shell_set_program (const gchar *path);

/**
 * bacon_shell_get_program:
 *
 * The program that bacon_shell_set_program() speaks of.  A host that wants a
 * script to run in a process of its own, to give it a time limit or to have
 * its output, runs this one: it is of the version of the library.
 * `--norc --no-modules` makes its shell the bare one that bacon_shell_new()
 * and bacon_shell_register_default_builtins() give.
 *
 * Returns: (transfer full) (nullable): the path of a fitting bacon
 */
gchar *bacon_shell_get_program (void);

/**
 * bacon_shell_register_builtin:
 * @self: a #BaconShell
 * @name: the builtin command name
 * @command: (transfer none): a #BaconCommand implementing the builtin
 *
 * Registers a builtin command with the shell.  If a builtin with
 * the same name already exists it is replaced.
 */
void bacon_shell_register_builtin (BaconShell   *self,
                                    const gchar *name,
                                    BaconCommand *command);

/**
 * bacon_shell_lookup_command:
 * @self: a #BaconShell
 * @name: the command name to look up
 *
 * Resolves @name by searching builtins, then shell functions, then
 * the PATH.  Returns the first matching #BaconExecutable.
 *
 * Returns: (transfer full) (nullable): a #BaconExecutable, or %NULL
 *     if the command was not found.  The caller owns the reference.
 */
BaconExecutable *bacon_shell_lookup_command (BaconShell   *self,
                                             const gchar *name);

/**
 * bacon_shell_find_in_path:
 * @self: a #BaconShell
 * @name: a command name
 *
 * Searches @name on the shell's PATH and remembers the result in the
 * command hash (the table `hash` lists).  Names containing `/` are
 * checked as-is and are not hashed.  Empty PATH entries mean the
 * current directory; an unset PATH has no fallback.
 *
 * Returns: (transfer full) (nullable): the resolved path, or %NULL
 *     if @name is not an executable regular file.  Free with g_free().
 */
gchar *bacon_shell_find_in_path (BaconShell   *self,
                                 const gchar *name);

/**
 * bacon_shell_hash_lookup:
 * @self: a #BaconShell
 * @name: a command name
 *
 * Returns the hashed path for @name, if any.  Does not search PATH
 * and does not verify that the file still exists.
 *
 * Returns: (transfer none) (nullable): the cached path, or %NULL
 */
const gchar *bacon_shell_hash_lookup (BaconShell   *self,
                                      const gchar *name);

/**
 * bacon_shell_hash_clear:
 * @self: a #BaconShell
 *
 * Forgets every remembered command path (`hash -r`).  Assigning PATH
 * also clears this table.
 */
void bacon_shell_hash_clear (BaconShell *self);

/**
 * bacon_shell_hash_size:
 * @self: a #BaconShell
 *
 * Returns: the number of remembered command paths
 */
guint bacon_shell_hash_size (BaconShell *self);

/**
 * bacon_shell_hash_foreach:
 * @self: a #BaconShell
 * @func: callback invoked for each entry (key=name, value=path)
 * @user_data: data passed to @func
 *
 * Iterates the command hash in table order.
 */
void bacon_shell_hash_foreach (BaconShell *self,
                               GHFunc      func,
                               gpointer    user_data);

/**
 * bacon_shell_list_path_commands:
 * @self: a #BaconShell
 *
 * Returns the executable basenames currently on the shell's PATH.
 * Built lazily on first use and discarded when PATH is assigned, so
 * tab completion and "did you mean?" do not readdir/stat the whole
 * PATH on every keystroke.
 *
 * Returns: (transfer none) (element-type utf8): the cached names.
 *     Do not modify or free the array.
 */
GPtrArray *bacon_shell_list_path_commands (BaconShell *self);

/**
 * bacon_shell_consume_interrupt:
 *
 * Returns %TRUE if SIGINT (Ctrl+C) arrived since the last consume
 * and clears the flag.  Nested prompts (the typo-correction
 * "Did you mean?" question) use this so an interrupt is not treated
 * as the default Yes.
 *
 * Returns: %TRUE if an interrupt was pending
 */
gboolean bacon_shell_consume_interrupt (void);

/**
 * bacon_shell_has_function:
 * @self: a #BaconShell
 * @name: the shell function name
 *
 * Checks functions defined in this shell, without executing their bodies.
 * This does not inspect C REPL symbols or function directories.
 *
 * Returns: %TRUE if @name is a defined shell function
 */
gboolean bacon_shell_has_function (BaconShell *self, const gchar *name);

/**
 * bacon_shell_get_alias:
 * @self: a #BaconShell
 * @name: the alias name
 *
 * Retrieves the expansion for alias @name.
 *
 * Returns: (transfer none) (nullable): the alias value, or %NULL
 */
const gchar *bacon_shell_get_alias (BaconShell   *self,
                                     const gchar *name);

/**
 * bacon_shell_set_alias:
 * @self: a #BaconShell
 * @name: the alias name
 * @value: the alias expansion text
 *
 * Defines or replaces an alias.
 */
void bacon_shell_set_alias (BaconShell   *self,
                             const gchar *name,
                             const gchar *value);

/**
 * bacon_shell_remove_alias:
 * @self: a #BaconShell
 * @name: the alias name to remove
 *
 * Removes the alias @name.
 */
void bacon_shell_remove_alias (BaconShell   *self,
                                const gchar *name);

/**
 * bacon_shell_has_alias:
 * @self: a #BaconShell
 * @name: the alias name to check
 *
 * Returns: %TRUE if @name is a defined alias
 */
gboolean bacon_shell_has_alias (BaconShell   *self,
                                 const gchar *name);

/**
 * bacon_shell_clear_aliases:
 * @self: a #BaconShell
 *
 * Removes all defined aliases.
 */
void bacon_shell_clear_aliases (BaconShell *self);

/**
 * bacon_shell_foreach_alias:
 * @self: a #BaconShell
 * @func: callback invoked for each alias (key=name, value=expansion)
 * @user_data: data passed to @func
 *
 * Iterates over all defined aliases.
 */
void bacon_shell_foreach_alias (BaconShell   *self,
                                  GHFunc        func,
                                  gpointer      user_data);

/**
 * bacon_shell_get_builtin:
 * @self: a #BaconShell
 * @name: a command name
 *
 * Looks up a registered builtin by name.
 *
 * Returns: (transfer none) (nullable): the #BaconCommand registered
 *     under @name, or %NULL if no builtin has that name
 */
/**
 * bacon_shell_report_unbound_variable:
 * @self: a #BaconShell
 * @name: the variable that was referenced while unset
 *
 * Reports a reference to an unset variable under `set -u`.  Prints the
 * diagnostic and marks the current line as failed so the shell can
 * abandon it, matching bash's "unbound variable" behaviour.
 *
 * The expander has no error channel of its own -- it returns a string --
 * so this is how nounset is signalled back to the shell.
 */
void bacon_shell_report_unbound_variable (BaconShell  *self,
                                          const gchar *name);

BaconCommand *bacon_shell_get_builtin (BaconShell  *self,
                                       const gchar *name);

/**
 * bacon_shell_foreach_builtin:
 * @self: a #BaconShell
 * @func: callback invoked for each builtin (key=name, value=BaconCommand*)
 * @user_data: data passed to @func
 *
 * Iterates over all registered builtin commands.
 */
void bacon_shell_foreach_builtin (BaconShell   *self,
                                    GHFunc        func,
                                    gpointer      user_data);

/**
 * bacon_shell_source_file:
 * @self: a #BaconShell
 * @path: path to the file to source
 * @error: return location for a #GError, or %NULL
 *
 * Reads and executes each line of the file at @path in the current
 * shell context (equivalent to ". path").
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean bacon_shell_source_file (BaconShell    *self,
                                   const gchar  *path,
                                   GError      **error);

/**
 * bacon_shell_get_environment:
 * @self: a #BaconShell
 *
 * Returns the shell's environment.
 *
 * Returns: (transfer none): the #BaconEnvironment
 */
BaconEnvironment *bacon_shell_get_environment (BaconShell *self);

/**
 * bacon_shell_get_history:
 * @self: a #BaconShell
 *
 * Returns the shell's command history.
 *
 * Returns: (transfer none): the #BaconHistory
 */
BaconHistory *bacon_shell_get_history (BaconShell *self);

/**
 * bacon_shell_get_job_manager:
 * @self: a #BaconShell
 *
 * Returns the shell's job manager.
 *
 * Returns: (transfer none): the #BaconJobManager
 */
BaconJobManager *bacon_shell_get_job_manager (BaconShell *self);

/**
 * bacon_shell_get_module_manager:
 * @self: a #BaconShell
 *
 * Returns the shell's module manager.
 *
 * Returns: (transfer none) (nullable): the #BaconModuleManager
 */
BaconModuleManager *bacon_shell_get_module_manager (BaconShell *self);

/**
 * bacon_shell_notify_directory_changed:
 * @self: a #BaconShell
 * @old_path: (nullable): the working directory before the change
 * @new_path: the working directory after the change
 *
 * Announces a working-directory change: emits #BaconShell::directory-changed
 * and dispatches the #BaconDirectoryHook chain so modules such as direnv
 * and git can react.
 *
 * Builtins that call chdir() must call this; nothing else discovers the
 * change on its own.
 */
void bacon_shell_notify_directory_changed (BaconShell  *self,
                                           const gchar *old_path,
                                           const gchar *new_path);

/**
 * bacon_shell_get_config:
 * @self: a #BaconShell
 *
 * Returns the shell's configuration.
 *
 * Returns: (transfer none): the #BaconConfig
 */
BaconConfig *bacon_shell_get_config (BaconShell *self);

/**
 * bacon_shell_get_flags:
 * @self: a #BaconShell
 *
 * Returns the current shell flags.
 *
 * Returns: the #BaconFlags
 */
BaconFlags bacon_shell_get_flags (BaconShell *self);

/**
 * bacon_shell_set_flags:
 * @self: a #BaconShell
 * @flags: the new flags
 *
 * Sets the shell flags.
 */
void bacon_shell_set_flags (BaconShell *self,
                             BaconFlags  flags);

/**
 * bacon_shell_apply_readline_editing_mode:
 * @self: a #BaconShell
 *
 * Applies the shell's vi/emacs preference to GNU readline.
 *
 * Called from the interactive REPL after `rl_initialize()` and inputrc
 * so that `set -o vi` / `set -o emacs` in an RC file (which runs before
 * readline starts) still takes effect.  Explicit %BACON_FLAG_VI or
 * %BACON_FLAG_EMACS wins over `$VISUAL`/`$EDITOR` auto-detection; if
 * neither flag is set, a vi-like `$VISUAL` or `$EDITOR` selects vi
 * mode, otherwise the current readline/inputrc mode is left alone.
 */
void bacon_shell_apply_readline_editing_mode (BaconShell *self);

/**
 * bacon_shell_get_last_exit_code:
 * @self: a #BaconShell
 *
 * Returns the exit code of the last executed command ($?).
 *
 * Returns: the exit code
 */
gint bacon_shell_get_last_exit_code (BaconShell *self);

/**
 * bacon_shell_set_last_exit_code:
 * @self: a #BaconShell
 * @code: the exit code
 *
 * Sets the last exit code.
 */
void bacon_shell_set_last_exit_code (BaconShell *self,
                                      gint       code);

/**
 * bacon_shell_quit:
 * @self: a #BaconShell
 *
 * Signals the shell to exit its main loop.
 */
void bacon_shell_quit (BaconShell *self);

/**
 * bacon_shell_shutdown:
 * @self: a #BaconShell
 *
 * Performs end-of-session work: runs any `trap ... EXIT` action,
 * dispatches #BaconStartupShutdown shutdown hooks, and saves history.
 *
 * Safe to call more than once; only the first call does anything.
 *
 * Every execution mode must call this. It used to live inline at the
 * end of bacon_shell_run(), so a `-c` command, a script and piped stdin
 * exited without running an EXIT trap, without telling modules the
 * shell was going away, and without saving history.
 */
void bacon_shell_shutdown (BaconShell *self);

/**
 * bacon_shell_execute_c_block:
 * @self: a #BaconShell
 * @code: C source code (body of main, without outer braces)
 *
 * Compiles and executes a multi-line C block.  The @code is wrapped
 * in a main() function with standard headers (GLib, stdio, etc.).
 *
 * Returns: the exit code of the compiled program
 */
gint bacon_shell_execute_c_block (BaconShell   *self,
                                    const gchar *code);

/**
 * bacon_shell_execute_lines:
 * @self: a #BaconShell
 * @lines: %NULL-terminated array of lines
 *
 * Executes an array of lines, handling multi-line C block
 * accumulation ({ ... }).  Use this instead of calling
 * bacon_shell_execute_line() in a loop when the input may
 * contain C blocks.
 */
void bacon_shell_execute_lines (BaconShell  *self,
                                  gchar     **lines);

/**
 * bacon_shell_generate_c_source:
 * @code: C source code (may contain file-scope and main-body items)
 *
 * Partitions @code into file-scope definitions and main-body
 * statements and returns the complete, compilable C source that
 * bacon would generate.  This is the `--generate-c` inspection
 * path — it shows what gcc would receive without compiling.
 *
 * Returns: (transfer full): the generated C source.  Free with g_free().
 */
gchar *bacon_shell_generate_c_source (const gchar *code);

G_END_DECLS

#endif /* BACON_SHELL_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module-manager.h - Module lifecycle manager */

#ifndef CRSH_MODULE_MANAGER_H
#define CRSH_MODULE_MANAGER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "crsh-module.h"

G_BEGIN_DECLS

#define CRSH_TYPE_MODULE_MANAGER (crsh_module_manager_get_type())

G_DECLARE_FINAL_TYPE(CrshModuleManager, crsh_module_manager, CRSH, MODULE_MANAGER, GObject)

/**
 * CRSH_MODULE_ERROR:
 *
 * Error domain for module loading and registration operations.
 */
#define CRSH_MODULE_ERROR (crsh_module_error_quark())

GQuark crsh_module_error_quark (void);

/**
 * CrshModuleError:
 * @CRSH_MODULE_ERROR_LOAD: Failed to load the shared library.
 * @CRSH_MODULE_ERROR_SYMBOL: Required symbol not found in module.
 * @CRSH_MODULE_ERROR_TYPE: Registered type is not a #CrshModule subclass.
 * @CRSH_MODULE_ERROR_REGISTER: Module registration failed (e.g. duplicate name).
 *
 * Error codes for the %CRSH_MODULE_ERROR domain.
 */
typedef enum
{
    CRSH_MODULE_ERROR_LOAD,
    CRSH_MODULE_ERROR_SYMBOL,
    CRSH_MODULE_ERROR_TYPE,
    CRSH_MODULE_ERROR_REGISTER
} CrshModuleError;

/**
 * CrshHookType:
 * @CRSH_HOOK_INPUT_FILTER: Pre-parse input text transformation.
 * @CRSH_HOOK_COMMAND_INTERCEPTOR: Post-parse command interception.
 * @CRSH_HOOK_OUTPUT_FILTER: Output text transformation.
 * @CRSH_HOOK_PROMPT: Prompt segment generation.
 * @CRSH_HOOK_COMPLETION: Tab-completion candidate generation.
 * @CRSH_HOOK_DIRECTORY_CHANGED: Working directory change notification.
 * @CRSH_HOOK_VARIABLE_CHANGED: Shell variable change notification.
 * @CRSH_HOOK_JOB_STARTED: Background job started notification.
 * @CRSH_HOOK_JOB_FINISHED: Background job finished notification.
 * @CRSH_HOOK_JOB_STOPPED: Background job stopped notification.
 * @CRSH_HOOK_ERROR: Command error interception.
 * @CRSH_HOOK_PIPELINE_STAGE: Pipeline stage start/complete notification.
 * @CRSH_HOOK_SIGNAL: Signal interception.
 * @CRSH_HOOK_STARTUP: Shell startup notification.
 * @CRSH_HOOK_SHUTDOWN: Shell shutdown notification.
 * @CRSH_HOOK_LAST: Sentinel value (not a valid hook type).
 *
 * Enumeration of all hook types that the module manager dispatches.
 * Each hook type corresponds to one or more GInterface types that
 * modules may implement.
 */
typedef enum
{
    CRSH_HOOK_INPUT_FILTER = 0,
    CRSH_HOOK_COMMAND_INTERCEPTOR,
    CRSH_HOOK_OUTPUT_FILTER,
    CRSH_HOOK_PROMPT,
    CRSH_HOOK_COMPLETION,
    CRSH_HOOK_DIRECTORY_CHANGED,
    CRSH_HOOK_VARIABLE_CHANGED,
    CRSH_HOOK_JOB_STARTED,
    CRSH_HOOK_JOB_FINISHED,
    CRSH_HOOK_JOB_STOPPED,
    CRSH_HOOK_ERROR,
    CRSH_HOOK_PIPELINE_STAGE,
    CRSH_HOOK_SIGNAL,
    CRSH_HOOK_STARTUP,
    CRSH_HOOK_SHUTDOWN,
    CRSH_HOOK_LAST
} CrshHookType;

/**
 * CrshModuleRegisterFunc:
 *
 * Function pointer type for the `crsh_module_register` symbol that
 * every loadable module must export.  It returns the #GType of the
 * module's concrete #CrshModule subclass.
 *
 * Returns: the #GType of the module implementation
 */
typedef GType (*CrshModuleRegisterFunc)(void);

/* --- construction --- */

/**
 * crsh_module_manager_new:
 *
 * Creates a new empty module manager with no modules loaded.
 *
 * Returns: (transfer full): a new #CrshModuleManager
 */
CrshModuleManager *crsh_module_manager_new (void);

/* --- module loading --- */

/**
 * crsh_module_manager_load_module:
 * @self: a #CrshModuleManager
 * @path: path to a module shared library (.so)
 * @error: return location for a #GError, or %NULL
 *
 * Loads a single module from the given shared library.  The library
 * must export a `crsh_module_register` function that returns the
 * #GType of a #CrshModule subclass.  On success the module is
 * instantiated, registered, and the library is made resident.
 *
 * Returns: (transfer none) (nullable): the loaded #CrshModule, or
 *          %NULL on error
 */
CrshModule *crsh_module_manager_load_module (CrshModuleManager  *self,
                                             const gchar        *path,
                                             GError            **error);

/**
 * crsh_module_manager_load_from_directory:
 * @self: a #CrshModuleManager
 * @directory: path to a directory containing module .so files
 *
 * Scans @directory for files ending in ".so" and attempts to load
 * each one via crsh_module_manager_load_module().  Errors from
 * individual modules are logged as warnings but do not prevent
 * loading the remaining modules.
 *
 * Returns: the number of modules successfully loaded
 */
guint crsh_module_manager_load_from_directory (CrshModuleManager *self,
                                               const gchar       *directory);

/* --- registration --- */

/**
 * crsh_module_manager_register:
 * @self: a #CrshModuleManager
 * @module: a #CrshModule to register
 *
 * Registers a module with the manager.  The module's name (from
 * crsh_module_get_name()) must be unique.  The manager auto-detects
 * which hook interfaces the module implements and inserts it into
 * the appropriate priority-sorted hook chains.
 *
 * The manager takes a reference on @module.
 *
 * Returns: %TRUE if the module was registered, %FALSE if a module
 *          with the same name already exists
 */
gboolean crsh_module_manager_register (CrshModuleManager *self,
                                       CrshModule        *module);

/**
 * crsh_module_manager_unregister:
 * @self: a #CrshModuleManager
 * @name: the name of the module to unregister
 *
 * Removes the named module from the manager, deactivating it first
 * if necessary.  The module is removed from all hook chains and the
 * manager releases its reference.
 *
 * Returns: %TRUE if the module was found and removed, %FALSE if
 *          no module with that name was registered
 */
gboolean crsh_module_manager_unregister (CrshModuleManager *self,
                                         const gchar       *name);

/**
 * crsh_module_manager_get_module:
 * @self: a #CrshModuleManager
 * @name: the module name to look up
 *
 * Looks up a registered module by name.
 *
 * Returns: (transfer none) (nullable): the #CrshModule, or %NULL
 *          if not found
 */
CrshModule *crsh_module_manager_get_module (CrshModuleManager *self,
                                            const gchar       *name);

/**
 * crsh_module_manager_list_modules:
 * @self: a #CrshModuleManager
 *
 * Returns a list of all registered modules.  The list and its
 * contents are owned by the caller.
 *
 * Returns: (transfer container) (element-type CrshModule): a #GList
 *          of #CrshModule pointers.  Free the list with g_list_free().
 */
GList *crsh_module_manager_list_modules (CrshModuleManager *self);

/* --- lifecycle --- */

/**
 * crsh_module_manager_activate_all:
 * @self: a #CrshModuleManager
 *
 * Activates all registered modules that are not already active.
 * Modules that fail to activate are logged as warnings.
 */
void crsh_module_manager_activate_all (CrshModuleManager *self);

/**
 * crsh_module_manager_deactivate_all:
 * @self: a #CrshModuleManager
 *
 * Deactivates all registered modules that are currently active.
 */
void crsh_module_manager_deactivate_all (CrshModuleManager *self);

/**
 * crsh_module_manager_set_config:
 * @self: a #CrshModuleManager
 * @config: (nullable): the configuration object to distribute
 *
 * Distributes a configuration object to all registered modules
 * by calling crsh_module_configure() on each one.
 */
void crsh_module_manager_set_config (CrshModuleManager *self,
                                     gpointer           config);

/* --- context setters/getters --- */

/**
 * crsh_module_manager_set_shell:
 * @self: a #CrshModuleManager
 * @shell: (nullable): the shell instance, or %NULL to clear
 *
 * Stores a weak reference to the shell instance for use by
 * hook dispatch functions.
 */
void crsh_module_manager_set_shell (CrshModuleManager *self,
                                    gpointer           shell);

/**
 * crsh_module_manager_get_shell:
 * @self: a #CrshModuleManager
 *
 * Returns the stored shell instance.
 *
 * Returns: (transfer none) (nullable): the shell instance, or %NULL
 */
gpointer crsh_module_manager_get_shell (CrshModuleManager *self);

/**
 * crsh_module_manager_set_environment:
 * @self: a #CrshModuleManager
 * @environment: (nullable): the environment instance, or %NULL to clear
 *
 * Stores a weak reference to the shell environment object.
 */
void crsh_module_manager_set_environment (CrshModuleManager *self,
                                          gpointer           environment);

/**
 * crsh_module_manager_get_environment:
 * @self: a #CrshModuleManager
 *
 * Returns the stored environment instance.
 *
 * Returns: (transfer none) (nullable): the environment, or %NULL
 */
gpointer crsh_module_manager_get_environment (CrshModuleManager *self);

/**
 * crsh_module_manager_set_history:
 * @self: a #CrshModuleManager
 * @history: (nullable): the history instance, or %NULL to clear
 *
 * Stores a weak reference to the shell history object.
 */
void crsh_module_manager_set_history (CrshModuleManager *self,
                                      gpointer           history);

/**
 * crsh_module_manager_get_history:
 * @self: a #CrshModuleManager
 *
 * Returns the stored history instance.
 *
 * Returns: (transfer none) (nullable): the history, or %NULL
 */
gpointer crsh_module_manager_get_history (CrshModuleManager *self);

/**
 * crsh_module_manager_set_job_manager:
 * @self: a #CrshModuleManager
 * @job_manager: (nullable): the job manager instance, or %NULL to clear
 *
 * Stores a weak reference to the job manager object.
 */
void crsh_module_manager_set_job_manager (CrshModuleManager *self,
                                          gpointer           job_manager);

/**
 * crsh_module_manager_get_job_manager:
 * @self: a #CrshModuleManager
 *
 * Returns the stored job manager instance.
 *
 * Returns: (transfer none) (nullable): the job manager, or %NULL
 */
gpointer crsh_module_manager_get_job_manager (CrshModuleManager *self);

/* --- hook dispatch: consumable (first non-NULL/TRUE wins) --- */

/**
 * crsh_module_manager_dispatch_input_filter:
 * @self: a #CrshModuleManager
 * @text: the raw input text
 * @len: length of @text in bytes, or 0 if NUL-terminated
 * @out_len: (out) (optional): return location for output length
 *
 * Dispatches the input filter hook.  Each active module implementing
 * #CrshInputFilter is called in priority order.  The first module
 * that returns a non-%NULL result wins; remaining modules are skipped.
 *
 * Returns: (transfer full) (nullable): filtered text, or %NULL if
 *          no module handled it.  Free with g_free().
 */
gchar *crsh_module_manager_dispatch_input_filter (CrshModuleManager *self,
                                                  const gchar       *text,
                                                  gsize              len,
                                                  gsize             *out_len);

/**
 * crsh_module_manager_dispatch_command_interceptor:
 * @self: a #CrshModuleManager
 * @pipeline: the parsed pipeline
 * @exit_code: (out): return location for the exit code
 *
 * Dispatches the command interceptor hook.  The first active module
 * that returns %TRUE fully handles the command; @exit_code is set
 * and normal execution is skipped.
 *
 * Returns: %TRUE if the command was intercepted, %FALSE otherwise
 */
gboolean crsh_module_manager_dispatch_command_interceptor (CrshModuleManager *self,
                                                           gpointer           pipeline,
                                                           gint              *exit_code);

/**
 * crsh_module_manager_dispatch_output_filter:
 * @self: a #CrshModuleManager
 * @text: the raw output text
 * @len: length of @text in bytes, or 0 if NUL-terminated
 * @out_len: (out) (optional): return location for output length
 *
 * Dispatches the output filter hook.  The first active module
 * returning non-%NULL wins.
 *
 * Returns: (transfer full) (nullable): filtered text, or %NULL.
 *          Free with g_free().
 */
gchar *crsh_module_manager_dispatch_output_filter (CrshModuleManager *self,
                                                   const gchar       *text,
                                                   gsize              len,
                                                   gsize             *out_len);

/**
 * crsh_module_manager_dispatch_prompt:
 * @self: a #CrshModuleManager
 * @shell: the shell instance
 *
 * Dispatches the prompt hook.  All active #CrshPromptProvider modules
 * are called in priority order and their results are collected into
 * a single array of prompt segment strings.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *          prompt segment strings.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_module_manager_dispatch_prompt (CrshModuleManager *self,
                                                gpointer           shell);

/**
 * crsh_module_manager_dispatch_completion:
 * @self: a #CrshModuleManager
 * @line: the current input line
 * @cursor_pos: cursor position in @line (byte offset)
 *
 * Dispatches the completion hook.  All active #CrshCompletionProvider
 * modules are called in priority order and their results are merged
 * into a single array.
 *
 * Returns: (transfer full) (element-type utf8) (nullable): a #GPtrArray
 *          of completion strings, or %NULL.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_module_manager_dispatch_completion (CrshModuleManager *self,
                                                    const gchar       *line,
                                                    guint              cursor_pos);

/**
 * crsh_module_manager_dispatch_error:
 * @self: a #CrshModuleManager
 * @pipeline: the pipeline that produced the error
 * @error: the #GError describing the failure
 * @exit_code: the exit code of the failed command
 *
 * Dispatches the error hook.  The first active error-hook module
 * returning %TRUE is considered to have handled the error.
 *
 * Returns: %TRUE if the error was handled, %FALSE otherwise
 */
gboolean crsh_module_manager_dispatch_error (CrshModuleManager *self,
                                             gpointer           pipeline,
                                             const GError      *error,
                                             gint               exit_code);

/**
 * crsh_module_manager_dispatch_signal:
 * @self: a #CrshModuleManager
 * @signum: the signal number
 *
 * Dispatches the signal hook.  The first active signal-hook module
 * returning %TRUE is considered to have handled the signal.
 *
 * Returns: %TRUE if the signal was handled, %FALSE otherwise
 */
gboolean crsh_module_manager_dispatch_signal (CrshModuleManager *self,
                                              gint               signum);

/* --- hook dispatch: non-consumable (call all) --- */

/**
 * crsh_module_manager_dispatch_directory_changed:
 * @self: a #CrshModuleManager
 * @old_path: the previous working directory
 * @new_path: the new working directory
 *
 * Dispatches the directory-changed hook to all active modules
 * implementing #CrshDirectoryHook.
 */
void crsh_module_manager_dispatch_directory_changed (CrshModuleManager *self,
                                                     const gchar       *old_path,
                                                     const gchar       *new_path);

/**
 * crsh_module_manager_dispatch_variable_changed:
 * @self: a #CrshModuleManager
 * @name: the variable name
 * @old_value: (nullable): the previous value
 * @new_value: (nullable): the new value
 *
 * Dispatches the variable-changed hook to all active modules
 * implementing #CrshVariableHook.
 */
void crsh_module_manager_dispatch_variable_changed (CrshModuleManager *self,
                                                    const gchar       *name,
                                                    const gchar       *old_value,
                                                    const gchar       *new_value);

/**
 * crsh_module_manager_dispatch_job_started:
 * @self: a #CrshModuleManager
 * @job: the job that started
 *
 * Dispatches the job-started hook to all active #CrshJobHook modules.
 */
void crsh_module_manager_dispatch_job_started (CrshModuleManager *self,
                                               gpointer           job);

/**
 * crsh_module_manager_dispatch_job_finished:
 * @self: a #CrshModuleManager
 * @job: the job that finished
 * @exit_code: the job's exit code
 *
 * Dispatches the job-finished hook to all active #CrshJobHook modules.
 */
void crsh_module_manager_dispatch_job_finished (CrshModuleManager *self,
                                                gpointer           job,
                                                gint               exit_code);

/**
 * crsh_module_manager_dispatch_job_stopped:
 * @self: a #CrshModuleManager
 * @job: the job that was stopped
 *
 * Dispatches the job-stopped hook to all active #CrshJobHook modules.
 */
void crsh_module_manager_dispatch_job_stopped (CrshModuleManager *self,
                                               gpointer           job);

/**
 * crsh_module_manager_dispatch_pipeline_stage_started:
 * @self: a #CrshModuleManager
 * @pipeline: the pipeline
 * @stage_index: the index of the stage that started
 *
 * Dispatches the pipeline-stage-started hook to all active modules
 * implementing the pipeline stage interface.
 */
void crsh_module_manager_dispatch_pipeline_stage_started (CrshModuleManager *self,
                                                          gpointer           pipeline,
                                                          guint              stage_index);

/**
 * crsh_module_manager_dispatch_pipeline_stage_completed:
 * @self: a #CrshModuleManager
 * @pipeline: the pipeline
 * @stage_index: the index of the stage that completed
 * @exit_code: the stage's exit code
 *
 * Dispatches the pipeline-stage-completed hook to all active modules
 * implementing the pipeline stage interface.
 */
void crsh_module_manager_dispatch_pipeline_stage_completed (CrshModuleManager *self,
                                                            gpointer           pipeline,
                                                            guint              stage_index,
                                                            gint               exit_code);

/**
 * crsh_module_manager_dispatch_startup:
 * @self: a #CrshModuleManager
 * @shell: the shell instance
 *
 * Dispatches the startup hook to all active modules implementing
 * the lifecycle interface.  Called once when the shell starts.
 */
void crsh_module_manager_dispatch_startup (CrshModuleManager *self,
                                           gpointer           shell);

/**
 * crsh_module_manager_dispatch_shutdown:
 * @self: a #CrshModuleManager
 * @shell: the shell instance
 *
 * Dispatches the shutdown hook to all active modules implementing
 * the lifecycle interface.  Called once when the shell is exiting.
 */
void crsh_module_manager_dispatch_shutdown (CrshModuleManager *self,
                                            gpointer           shell);

G_END_DECLS

#endif /* CRSH_MODULE_MANAGER_H */

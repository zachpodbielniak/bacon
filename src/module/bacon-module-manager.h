/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module-manager.h - Module lifecycle manager */

#ifndef BACON_MODULE_MANAGER_H
#define BACON_MODULE_MANAGER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "bacon-module.h"

G_BEGIN_DECLS

#define BACON_TYPE_MODULE_MANAGER (bacon_module_manager_get_type())

G_DECLARE_FINAL_TYPE(BaconModuleManager, bacon_module_manager, BACON, MODULE_MANAGER, GObject)

/**
 * BACON_MODULE_ERROR:
 *
 * Error domain for module loading and registration operations.
 */
#define BACON_MODULE_ERROR (bacon_module_error_quark())

GQuark bacon_module_error_quark (void);

/**
 * BaconModuleError:
 * @BACON_MODULE_ERROR_LOAD: Failed to load the shared library.
 * @BACON_MODULE_ERROR_SYMBOL: Required symbol not found in module.
 * @BACON_MODULE_ERROR_TYPE: Registered type is not a #BaconModule subclass.
 * @BACON_MODULE_ERROR_REGISTER: Module registration failed (e.g. duplicate name).
 *
 * Error codes for the %BACON_MODULE_ERROR domain.
 */
typedef enum
{
    BACON_MODULE_ERROR_LOAD,
    BACON_MODULE_ERROR_SYMBOL,
    BACON_MODULE_ERROR_TYPE,
    BACON_MODULE_ERROR_REGISTER
} BaconModuleError;

/**
 * BaconHookType:
 * @BACON_HOOK_INPUT_FILTER: Pre-parse input text transformation.
 * @BACON_HOOK_COMMAND_INTERCEPTOR: Post-parse command interception.
 * @BACON_HOOK_OUTPUT_FILTER: Output text transformation.
 * @BACON_HOOK_PROMPT: Prompt segment generation.
 * @BACON_HOOK_COMPLETION: Tab-completion candidate generation.
 * @BACON_HOOK_DIRECTORY_CHANGED: Working directory change notification.
 * @BACON_HOOK_VARIABLE_CHANGED: Shell variable change notification.
 * @BACON_HOOK_JOB_STARTED: Background job started notification.
 * @BACON_HOOK_JOB_FINISHED: Background job finished notification.
 * @BACON_HOOK_JOB_STOPPED: Background job stopped notification.
 * @BACON_HOOK_ERROR: Command error interception.
 * @BACON_HOOK_PIPELINE_STAGE: Pipeline stage start/complete notification.
 * @BACON_HOOK_SIGNAL: Signal interception.
 * @BACON_HOOK_STARTUP: Shell startup notification.
 * @BACON_HOOK_SHUTDOWN: Shell shutdown notification.
 * @BACON_HOOK_LAST: Sentinel value (not a valid hook type).
 *
 * Enumeration of all hook types that the module manager dispatches.
 * Each hook type corresponds to one or more GInterface types that
 * modules may implement.
 */
typedef enum
{
    BACON_HOOK_INPUT_FILTER = 0,
    BACON_HOOK_COMMAND_INTERCEPTOR,
    BACON_HOOK_OUTPUT_FILTER,
    BACON_HOOK_PROMPT,
    BACON_HOOK_COMPLETION,
    BACON_HOOK_DIRECTORY_CHANGED,
    BACON_HOOK_VARIABLE_CHANGED,
    BACON_HOOK_JOB_STARTED,
    BACON_HOOK_JOB_FINISHED,
    BACON_HOOK_JOB_STOPPED,
    BACON_HOOK_ERROR,
    BACON_HOOK_PIPELINE_STAGE,
    BACON_HOOK_SIGNAL,
    BACON_HOOK_STARTUP,
    BACON_HOOK_SHUTDOWN,
    BACON_HOOK_LAST
} BaconHookType;

/**
 * BaconModuleRegisterFunc:
 *
 * Function pointer type for the `bacon_module_register` symbol that
 * every loadable module must export.  It returns the #GType of the
 * module's concrete #BaconModule subclass.
 *
 * Returns: the #GType of the module implementation
 */
typedef GType (*BaconModuleRegisterFunc)(void);

/* --- construction --- */

/**
 * bacon_module_manager_new:
 *
 * Creates a new empty module manager with no modules loaded.
 *
 * Returns: (transfer full): a new #BaconModuleManager
 */
BaconModuleManager *bacon_module_manager_new (void);

/* --- module loading --- */

/**
 * bacon_module_manager_load_module:
 * @self: a #BaconModuleManager
 * @path: path to a module shared library (.so)
 * @error: return location for a #GError, or %NULL
 *
 * Loads a single module from the given shared library.  The library
 * must export a `bacon_module_register` function that returns the
 * #GType of a #BaconModule subclass.  On success the module is
 * instantiated, registered, and the library is made resident.
 *
 * Returns: (transfer none) (nullable): the loaded #BaconModule, or
 *          %NULL on error
 */
BaconModule *bacon_module_manager_load_module (BaconModuleManager  *self,
                                             const gchar        *path,
                                             GError            **error);

/**
 * bacon_module_manager_load_from_directory:
 * @self: a #BaconModuleManager
 * @directory: path to a directory containing module .so files
 *
 * Scans @directory for files ending in ".so" and attempts to load
 * each one via bacon_module_manager_load_module().  Errors from
 * individual modules are logged as warnings but do not prevent
 * loading the remaining modules.
 *
 * Returns: the number of modules successfully loaded
 */
guint bacon_module_manager_load_from_directory (BaconModuleManager *self,
                                               const gchar       *directory);

/* --- registration --- */

/**
 * bacon_module_manager_register:
 * @self: a #BaconModuleManager
 * @module: a #BaconModule to register
 *
 * Registers a module with the manager.  The module's name (from
 * bacon_module_get_name()) must be unique.  The manager auto-detects
 * which hook interfaces the module implements and inserts it into
 * the appropriate priority-sorted hook chains.
 *
 * The manager takes a reference on @module.
 *
 * Returns: %TRUE if the module was registered, %FALSE if a module
 *          with the same name already exists
 */
gboolean bacon_module_manager_register (BaconModuleManager *self,
                                       BaconModule        *module);

/**
 * bacon_module_manager_unregister:
 * @self: a #BaconModuleManager
 * @name: the name of the module to unregister
 *
 * Removes the named module from the manager, deactivating it first
 * if necessary.  The module is removed from all hook chains and the
 * manager releases its reference.
 *
 * Returns: %TRUE if the module was found and removed, %FALSE if
 *          no module with that name was registered
 */
gboolean bacon_module_manager_unregister (BaconModuleManager *self,
                                         const gchar       *name);

/**
 * bacon_module_manager_get_module:
 * @self: a #BaconModuleManager
 * @name: the module name to look up
 *
 * Looks up a registered module by name.
 *
 * Returns: (transfer none) (nullable): the #BaconModule, or %NULL
 *          if not found
 */
BaconModule *bacon_module_manager_get_module (BaconModuleManager *self,
                                            const gchar       *name);

/**
 * bacon_module_manager_list_modules:
 * @self: a #BaconModuleManager
 *
 * Returns a list of all registered modules.  The list and its
 * contents are owned by the caller.
 *
 * Returns: (transfer container) (element-type BaconModule): a #GList
 *          of #BaconModule pointers.  Free the list with g_list_free().
 */
GList *bacon_module_manager_list_modules (BaconModuleManager *self);

/* --- lifecycle --- */

/**
 * bacon_module_manager_activate_all:
 * @self: a #BaconModuleManager
 *
 * Activates all registered modules that are not already active.
 * Modules that fail to activate are logged as warnings.
 */
void bacon_module_manager_activate_all (BaconModuleManager *self);

/**
 * bacon_module_manager_deactivate_all:
 * @self: a #BaconModuleManager
 *
 * Deactivates all registered modules that are currently active.
 */
void bacon_module_manager_deactivate_all (BaconModuleManager *self);

/**
 * bacon_module_manager_set_config:
 * @self: a #BaconModuleManager
 * @config: (nullable): the configuration object to distribute
 *
 * Distributes a configuration object to all registered modules
 * by calling bacon_module_configure() on each one.
 */
void bacon_module_manager_set_config (BaconModuleManager *self,
                                     gpointer           config);

/* --- context setters/getters --- */

/**
 * bacon_module_manager_set_shell:
 * @self: a #BaconModuleManager
 * @shell: (nullable): the shell instance, or %NULL to clear
 *
 * Stores a weak reference to the shell instance for use by
 * hook dispatch functions.
 */
void bacon_module_manager_set_shell (BaconModuleManager *self,
                                    gpointer           shell);

/**
 * bacon_module_manager_get_shell:
 * @self: a #BaconModuleManager
 *
 * Returns the stored shell instance.
 *
 * Returns: (transfer none) (nullable): the shell instance, or %NULL
 */
gpointer bacon_module_manager_get_shell (BaconModuleManager *self);

/**
 * bacon_module_manager_set_environment:
 * @self: a #BaconModuleManager
 * @environment: (nullable): the environment instance, or %NULL to clear
 *
 * Stores a weak reference to the shell environment object.
 */
void bacon_module_manager_set_environment (BaconModuleManager *self,
                                          gpointer           environment);

/**
 * bacon_module_manager_get_environment:
 * @self: a #BaconModuleManager
 *
 * Returns the stored environment instance.
 *
 * Returns: (transfer none) (nullable): the environment, or %NULL
 */
gpointer bacon_module_manager_get_environment (BaconModuleManager *self);

/**
 * bacon_module_manager_set_history:
 * @self: a #BaconModuleManager
 * @history: (nullable): the history instance, or %NULL to clear
 *
 * Stores a weak reference to the shell history object.
 */
void bacon_module_manager_set_history (BaconModuleManager *self,
                                      gpointer           history);

/**
 * bacon_module_manager_get_history:
 * @self: a #BaconModuleManager
 *
 * Returns the stored history instance.
 *
 * Returns: (transfer none) (nullable): the history, or %NULL
 */
gpointer bacon_module_manager_get_history (BaconModuleManager *self);

/**
 * bacon_module_manager_set_job_manager:
 * @self: a #BaconModuleManager
 * @job_manager: (nullable): the job manager instance, or %NULL to clear
 *
 * Stores a weak reference to the job manager object.
 */
void bacon_module_manager_set_job_manager (BaconModuleManager *self,
                                          gpointer           job_manager);

/**
 * bacon_module_manager_get_job_manager:
 * @self: a #BaconModuleManager
 *
 * Returns the stored job manager instance.
 *
 * Returns: (transfer none) (nullable): the job manager, or %NULL
 */
gpointer bacon_module_manager_get_job_manager (BaconModuleManager *self);

/* --- hook dispatch: consumable (first non-NULL/TRUE wins) --- */

/**
 * bacon_module_manager_dispatch_input_filter:
 * @self: a #BaconModuleManager
 * @text: the raw input text
 * @len: length of @text in bytes, or 0 if NUL-terminated
 * @out_len: (out) (optional): return location for output length
 *
 * Dispatches the input filter hook.  Each active module implementing
 * #BaconInputFilter is called in priority order.  The first module
 * that returns a non-%NULL result wins; remaining modules are skipped.
 *
 * Returns: (transfer full) (nullable): filtered text, or %NULL if
 *          no module handled it.  Free with g_free().
 */
gchar *bacon_module_manager_dispatch_input_filter (BaconModuleManager *self,
                                                  const gchar       *text,
                                                  gsize              len,
                                                  gsize             *out_len);

/**
 * bacon_module_manager_dispatch_command_interceptor:
 * @self: a #BaconModuleManager
 * @pipeline: the parsed pipeline
 * @exit_code: (out): return location for the exit code
 *
 * Dispatches the command interceptor hook.  The first active module
 * that returns %TRUE fully handles the command; @exit_code is set
 * and normal execution is skipped.
 *
 * Returns: %TRUE if the command was intercepted, %FALSE otherwise
 */
gboolean bacon_module_manager_dispatch_command_interceptor (BaconModuleManager *self,
                                                           gpointer           pipeline,
                                                           gint              *exit_code);

/**
 * bacon_module_manager_dispatch_output_filter:
 * @self: a #BaconModuleManager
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
gchar *bacon_module_manager_dispatch_output_filter (BaconModuleManager *self,
                                                   const gchar       *text,
                                                   gsize              len,
                                                   gsize             *out_len);

/**
 * bacon_module_manager_dispatch_prompt:
 * @self: a #BaconModuleManager
 * @shell: the shell instance
 *
 * Dispatches the prompt hook.  All active #BaconPromptProvider modules
 * are called in priority order and their results are collected into
 * a single array of prompt segment strings.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *          prompt segment strings.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_module_manager_dispatch_prompt (BaconModuleManager *self,
                                                gpointer           shell);

/**
 * bacon_module_manager_dispatch_completion:
 * @self: a #BaconModuleManager
 * @line: the current input line
 * @cursor_pos: cursor position in @line (byte offset)
 *
 * Dispatches the completion hook.  All active #BaconCompletionProvider
 * modules are called in priority order and their results are merged
 * into a single array.
 *
 * Returns: (transfer full) (element-type utf8) (nullable): a #GPtrArray
 *          of completion strings, or %NULL.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_module_manager_dispatch_completion (BaconModuleManager *self,
                                                    const gchar       *line,
                                                    guint              cursor_pos);

/**
 * bacon_module_manager_dispatch_error:
 * @self: a #BaconModuleManager
 * @pipeline: the pipeline that produced the error
 * @error: the #GError describing the failure
 * @exit_code: the exit code of the failed command
 *
 * Dispatches the error hook.  The first active error-hook module
 * returning %TRUE is considered to have handled the error.
 *
 * Returns: %TRUE if the error was handled, %FALSE otherwise
 */
gboolean bacon_module_manager_dispatch_error (BaconModuleManager *self,
                                             gpointer           pipeline,
                                             const GError      *error,
                                             gint               exit_code);

/**
 * bacon_module_manager_dispatch_signal:
 * @self: a #BaconModuleManager
 * @signum: the signal number
 *
 * Dispatches the signal hook.  The first active signal-hook module
 * returning %TRUE is considered to have handled the signal.
 *
 * Returns: %TRUE if the signal was handled, %FALSE otherwise
 */
gboolean bacon_module_manager_dispatch_signal (BaconModuleManager *self,
                                              gint               signum);

/* --- hook dispatch: non-consumable (call all) --- */

/**
 * bacon_module_manager_dispatch_directory_changed:
 * @self: a #BaconModuleManager
 * @old_path: the previous working directory
 * @new_path: the new working directory
 *
 * Dispatches the directory-changed hook to all active modules
 * implementing #BaconDirectoryHook.
 */
void bacon_module_manager_dispatch_directory_changed (BaconModuleManager *self,
                                                     const gchar       *old_path,
                                                     const gchar       *new_path);

/**
 * bacon_module_manager_dispatch_variable_changed:
 * @self: a #BaconModuleManager
 * @name: the variable name
 * @old_value: (nullable): the previous value
 * @new_value: (nullable): the new value
 *
 * Dispatches the variable-changed hook to all active modules
 * implementing #BaconVariableHook.
 */
void bacon_module_manager_dispatch_variable_changed (BaconModuleManager *self,
                                                    const gchar       *name,
                                                    const gchar       *old_value,
                                                    const gchar       *new_value);

/**
 * bacon_module_manager_dispatch_job_started:
 * @self: a #BaconModuleManager
 * @job: the job that started
 *
 * Dispatches the job-started hook to all active #BaconJobHook modules.
 */
void bacon_module_manager_dispatch_job_started (BaconModuleManager *self,
                                               gpointer           job);

/**
 * bacon_module_manager_dispatch_job_finished:
 * @self: a #BaconModuleManager
 * @job: the job that finished
 * @exit_code: the job's exit code
 *
 * Dispatches the job-finished hook to all active #BaconJobHook modules.
 */
void bacon_module_manager_dispatch_job_finished (BaconModuleManager *self,
                                                gpointer           job,
                                                gint               exit_code);

/**
 * bacon_module_manager_dispatch_job_stopped:
 * @self: a #BaconModuleManager
 * @job: the job that was stopped
 *
 * Dispatches the job-stopped hook to all active #BaconJobHook modules.
 */
void bacon_module_manager_dispatch_job_stopped (BaconModuleManager *self,
                                               gpointer           job);

/**
 * bacon_module_manager_dispatch_pipeline_stage_started:
 * @self: a #BaconModuleManager
 * @pipeline: the pipeline
 * @stage_index: the index of the stage that started
 *
 * Dispatches the pipeline-stage-started hook to all active modules
 * implementing the pipeline stage interface.
 */
void bacon_module_manager_dispatch_pipeline_stage_started (BaconModuleManager *self,
                                                          gpointer           pipeline,
                                                          guint              stage_index);

/**
 * bacon_module_manager_dispatch_pipeline_stage_completed:
 * @self: a #BaconModuleManager
 * @pipeline: the pipeline
 * @stage_index: the index of the stage that completed
 * @exit_code: the stage's exit code
 *
 * Dispatches the pipeline-stage-completed hook to all active modules
 * implementing the pipeline stage interface.
 */
void bacon_module_manager_dispatch_pipeline_stage_completed (BaconModuleManager *self,
                                                            gpointer           pipeline,
                                                            guint              stage_index,
                                                            gint               exit_code);

/**
 * bacon_module_manager_dispatch_startup:
 * @self: a #BaconModuleManager
 * @shell: the shell instance
 *
 * Dispatches the startup hook to all active modules implementing
 * the lifecycle interface.  Called once when the shell starts.
 */
void bacon_module_manager_dispatch_startup (BaconModuleManager *self,
                                           gpointer           shell);

/**
 * bacon_module_manager_dispatch_shutdown:
 * @self: a #BaconModuleManager
 * @shell: the shell instance
 *
 * Dispatches the shutdown hook to all active modules implementing
 * the lifecycle interface.  Called once when the shell is exiting.
 */
void bacon_module_manager_dispatch_shutdown (BaconModuleManager *self,
                                            gpointer           shell);

G_END_DECLS

#endif /* BACON_MODULE_MANAGER_H */

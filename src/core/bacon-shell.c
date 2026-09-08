/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-shell.c - Top-level shell object implementation */

#define BACON_COMPILATION
#include "bacon-shell.h"
#include "bacon-environment.h"
#include "bacon-history.h"
#include "bacon-job-manager.h"
#include "bacon-config.h"
#include "bacon-parser.h"
#include "bacon-pipeline.h"
#include "bacon-pipeline-stage.h"
#include "bacon-io-context.h"
#include "bacon-glob.h"
#include "bacon-tab-complete.h"
#include "../interfaces/bacon-executable.h"
#include "../commands/bacon-command.h"
#include "../executables/bacon-external-command.h"
#include "../module/bacon-module-manager.h"
#include "../boxed/bacon-pipeline-result.h"
#include "../commands/bacon-break-command.h"
#include "../commands/bacon-continue-command.h"
#include "../commands/bacon-return-command.h"
#include "../commands/bacon-trap-command.h"
#include "../bacon-types.h"
#include <crispy.h>

#include <stdio.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>
#include <dirent.h>

/**
 * SECTION:bacon-shell
 * @title: BaconShell
 * @short_description: Top-level shell object
 *
 * #BaconShell is the central object of the Bourne-Ascended C Orchestration in a Nutshell.  It owns the
 * environment, history, job manager, module manager, parser, and
 * configuration, and provides the main REPL loop as well as single-line
 * execution.
 */

typedef struct _BaconShellPrivate BaconShellPrivate;

struct _BaconShellPrivate
{
    BaconEnvironment   *env;
    BaconHistory       *history;
    BaconJobManager    *job_manager;
    BaconModuleManager *module_manager;
    BaconParser        *parser;
    BaconConfig        *config;
    CrispyRepl         *c_repl;
    GMainLoop         *main_loop;

    GHashTable        *aliases;       /* gchar* -> gchar* */
    GHashTable        *builtins;      /* gchar* -> BaconCommand* */
    GHashTable        *shell_funcs;   /* gchar* -> gchar* (body) */
    GPtrArray         *function_dirs; /* (element-type gchar*) */
    GHashTable        *command_hash;  /* name -> resolved PATH (gchar*) */
    gchar            **path_dirs;     /* cached split of PATH */
    gchar             *path_dirs_value; /* PATH string path_dirs was built from */
    GPtrArray         *path_command_names; /* cached PATH executable basenames */

    BaconFlags          flags;
    gint               last_exit_code;
    gboolean           running;

    /*
     * Self-pipe used to defer module signal-handler dispatch out of the
     * raw signal handler into a safe (main-loop) context.  A handler
     * writes the received signum to sig_write_fd; the REPL drains
     * sig_read_fd and forwards each signum to
     * bacon_module_manager_dispatch_signal().
     */
    int               sig_pipe[2];
    gboolean          in_input_filter; /* re-entrancy guard for the input-filter chain */
    gboolean          unbound_error;   /* set -u: an unset variable was referenced */
    gboolean          did_shutdown;    /* bacon_shell_shutdown() has run */
};

struct _BaconShell
{
    GObject parent_instance;
};

enum
{
    PROP_0,
    PROP_ENVIRONMENT,
    PROP_HISTORY,
    PROP_JOB_MANAGER,
    PROP_MODULE_MANAGER,
    PROP_FLAGS,
    PROP_LAST_EXIT_CODE,
    N_PROPERTIES
};

static GParamSpec *properties[N_PROPERTIES];

enum
{
    SIGNAL_COMMAND_EXECUTED,
    SIGNAL_DIRECTORY_CHANGED,
    SIGNAL_PRE_EXECUTE,
    SIGNAL_POST_EXECUTE,
    SIGNAL_LINE_RECEIVED,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconShell, bacon_shell, G_TYPE_OBJECT)

/* ---- Property accessors ---- */

static void
bacon_shell_get_property(GObject    *object,
                         guint       prop_id,
                         GValue     *value,
                         GParamSpec *pspec)
{
    BaconShellPrivate *priv;

    priv = bacon_shell_get_instance_private(BACON_SHELL(object));

    switch (prop_id) {
    case PROP_ENVIRONMENT:
        g_value_set_object(value, priv->env);
        break;
    case PROP_HISTORY:
        g_value_set_object(value, priv->history);
        break;
    case PROP_JOB_MANAGER:
        g_value_set_object(value, priv->job_manager);
        break;
    case PROP_MODULE_MANAGER:
        g_value_set_object(value, priv->module_manager);
        break;
    case PROP_FLAGS:
        g_value_set_uint(value, (guint)priv->flags);
        break;
    case PROP_LAST_EXIT_CODE:
        g_value_set_int(value, priv->last_exit_code);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
bacon_shell_set_property(GObject      *object,
                         guint         prop_id,
                         const GValue *value,
                         GParamSpec   *pspec)
{
    BaconShellPrivate *priv;

    priv = bacon_shell_get_instance_private(BACON_SHELL(object));

    switch (prop_id) {
    case PROP_FLAGS:
        priv->flags = (BaconFlags)g_value_get_uint(value);
        break;
    case PROP_LAST_EXIT_CODE:
        priv->last_exit_code = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

/* ---- Dispose / Finalize ---- */

static void
bacon_shell_dispose(GObject *object)
{
    BaconShellPrivate *priv;

    priv = bacon_shell_get_instance_private(BACON_SHELL(object));

    g_clear_object(&priv->env);
    g_clear_object(&priv->history);
    g_clear_object(&priv->job_manager);
    g_clear_object(&priv->module_manager);
    g_clear_object(&priv->parser);
    g_clear_object(&priv->config);
    g_clear_object(&priv->c_repl);

    if (priv->main_loop != NULL) {
        g_main_loop_unref(priv->main_loop);
        priv->main_loop = NULL;
    }

    G_OBJECT_CLASS(bacon_shell_parent_class)->dispose(object);
}

static void
bacon_shell_finalize(GObject *object)
{
    BaconShellPrivate *priv;

    priv = bacon_shell_get_instance_private(BACON_SHELL(object));

    g_hash_table_destroy(priv->aliases);
    g_hash_table_destroy(priv->builtins);
    g_hash_table_destroy(priv->shell_funcs);
    g_hash_table_destroy(priv->command_hash);
    g_ptr_array_unref(priv->function_dirs);
    g_strfreev(priv->path_dirs);
    g_free(priv->path_dirs_value);
    if (priv->path_command_names != NULL)
        g_ptr_array_unref(priv->path_command_names);

    if (priv->sig_pipe[0] != -1)
        close(priv->sig_pipe[0]);
    if (priv->sig_pipe[1] != -1)
        close(priv->sig_pipe[1]);

    G_OBJECT_CLASS(bacon_shell_parent_class)->finalize(object);
}

/* ---- Class init ---- */

static void
bacon_shell_class_init(BaconShellClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->get_property = bacon_shell_get_property;
    object_class->set_property = bacon_shell_set_property;
    object_class->dispose = bacon_shell_dispose;
    object_class->finalize = bacon_shell_finalize;

    /**
     * BaconShell:environment:
     *
     * The shell's environment variable manager.
     */
    properties[PROP_ENVIRONMENT] =
        g_param_spec_object("environment",
                             "Environment",
                             "The shell environment",
                             BACON_TYPE_ENVIRONMENT,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * BaconShell:history:
     *
     * The shell's command history.
     */
    properties[PROP_HISTORY] =
        g_param_spec_object("history",
                             "History",
                             "The command history",
                             BACON_TYPE_HISTORY,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * BaconShell:job-manager:
     *
     * The shell's background job manager.
     */
    properties[PROP_JOB_MANAGER] =
        g_param_spec_object("job-manager",
                             "Job Manager",
                             "The background job manager",
                             BACON_TYPE_JOB_MANAGER,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * BaconShell:module-manager:
     *
     * The shell's module manager.
     */
    properties[PROP_MODULE_MANAGER] =
        g_param_spec_object("module-manager",
                             "Module Manager",
                             "The module manager",
                             BACON_TYPE_MODULE_MANAGER,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * BaconShell:flags:
     *
     * Flags controlling shell behavior.
     */
    properties[PROP_FLAGS] =
        g_param_spec_uint("flags",
                           "Flags",
                           "Shell behavior flags",
                           0, G_MAXUINT, BACON_FLAG_NONE,
                           G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);

    /**
     * BaconShell:last-exit-code:
     *
     * The exit code of the last executed command.
     */
    properties[PROP_LAST_EXIT_CODE] =
        g_param_spec_int("last-exit-code",
                          "Last Exit Code",
                          "Exit code of the last command",
                          G_MININT, G_MAXINT, 0,
                          G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, N_PROPERTIES, properties);

    /**
     * BaconShell::command-executed:
     * @self: the shell
     * @result: the #BaconPipelineResult
     *
     * Emitted after a command pipeline finishes execution.
     */
    signals[SIGNAL_COMMAND_EXECUTED] =
        g_signal_new("command-executed",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      BACON_TYPE_PIPELINE_RESULT);

    /**
     * BaconShell::directory-changed:
     * @self: the shell
     * @old_path: the previous working directory
     * @new_path: the new working directory
     *
     * Emitted when the working directory changes.
     */
    signals[SIGNAL_DIRECTORY_CHANGED] =
        g_signal_new("directory-changed",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 2,
                      G_TYPE_STRING, G_TYPE_STRING);

    /**
     * BaconShell::pre-execute:
     * @self: the shell
     * @pipeline: the #BaconPipeline about to be executed
     *
     * Emitted before a pipeline is executed.
     */
    signals[SIGNAL_PRE_EXECUTE] =
        g_signal_new("pre-execute",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      BACON_TYPE_PIPELINE);

    /**
     * BaconShell::post-execute:
     * @self: the shell
     * @result: the #BaconPipelineResult
     *
     * Emitted after a pipeline finishes execution.
     */
    signals[SIGNAL_POST_EXECUTE] =
        g_signal_new("post-execute",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      BACON_TYPE_PIPELINE_RESULT);

    /**
     * BaconShell::line-received:
     * @self: the shell
     * @text: the raw input line
     *
     * Emitted when a line of input is received from the user.
     */
    signals[SIGNAL_LINE_RECEIVED] =
        g_signal_new("line-received",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      G_TYPE_STRING);
}

/* ---- Instance init ---- */

static void
bacon_shell_init(BaconShell *self)
{
    BaconShellPrivate *priv;

    priv = bacon_shell_get_instance_private(self);

    priv->aliases = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_free);
    priv->builtins = g_hash_table_new_full(g_str_hash, g_str_equal,
                                            g_free, g_object_unref);
    priv->shell_funcs = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    priv->command_hash = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    priv->function_dirs = g_ptr_array_new_with_free_func(g_free);
    priv->path_dirs = NULL;
    priv->path_dirs_value = NULL;
    priv->path_command_names = NULL;

    priv->flags = BACON_FLAG_NONE;
    priv->last_exit_code = 0;
    priv->running = FALSE;
    priv->sig_pipe[0] = -1;
    priv->sig_pipe[1] = -1;
}

/* ---- Constructor ---- */


/* ---- Bridges from core signals to module hook chains ----
 *
 * BaconEnvironment and BaconJobManager already emit signals at exactly
 * the right moments, and neither should have to know the module manager
 * exists.  The shell owns both, so it connects to those signals and
 * forwards to the hook chains from here.  Without these bridges the
 * BaconVariableHook and BaconJobHook interfaces were declared, exposed
 * and documented, but never dispatched by anything.
 */

static void
on_env_variable_changed(BaconEnvironment *env,
                        const gchar      *name,
                        const gchar      *old_value,
                        const gchar      *new_value,
                        gpointer          user_data)
{
    BaconShell *self = BACON_SHELL(user_data);
    BaconShellPrivate *priv = bacon_shell_get_instance_private(self);

    (void)env;

    /*
     * bash flushes the command hash when PATH is assigned.  The
     * split-PATH cache has to go with it, or a later lookup would
     * walk the old directories.
     */
    if (g_strcmp0(name, "PATH") == 0) {
        g_hash_table_remove_all(priv->command_hash);
        g_strfreev(priv->path_dirs);
        priv->path_dirs = NULL;
        g_free(priv->path_dirs_value);
        priv->path_dirs_value = NULL;
        if (priv->path_command_names != NULL) {
            g_ptr_array_unref(priv->path_command_names);
            priv->path_command_names = NULL;
        }
    }

    if (priv->module_manager != NULL)
        bacon_module_manager_dispatch_variable_changed(
            priv->module_manager, name, old_value, new_value);
}

static void
on_job_started(BaconJobManager *jm,
               guint            job_id,
               gpointer         user_data)
{
    BaconShell *self = BACON_SHELL(user_data);
    BaconShellPrivate *priv = bacon_shell_get_instance_private(self);
    BaconJob *job;

    if (priv->module_manager == NULL)
        return;

    job = bacon_job_manager_get_job(jm, job_id);
    if (job != NULL)
        bacon_module_manager_dispatch_job_started(priv->module_manager, job);
}

static void
on_job_finished(BaconJobManager *jm,
                guint            job_id,
                gint             exit_code,
                gpointer         user_data)
{
    BaconShell *self = BACON_SHELL(user_data);
    BaconShellPrivate *priv = bacon_shell_get_instance_private(self);
    BaconJob *job;

    if (priv->module_manager == NULL)
        return;

    job = bacon_job_manager_get_job(jm, job_id);
    if (job != NULL)
        bacon_module_manager_dispatch_job_finished(priv->module_manager,
                                                   job, exit_code);
}

static void
on_job_stopped(BaconJobManager *jm,
               guint            job_id,
               gpointer         user_data)
{
    BaconShell *self = BACON_SHELL(user_data);
    BaconShellPrivate *priv = bacon_shell_get_instance_private(self);
    BaconJob *job;

    if (priv->module_manager == NULL)
        return;

    job = bacon_job_manager_get_job(jm, job_id);
    if (job != NULL)
        bacon_module_manager_dispatch_job_stopped(priv->module_manager, job);
}

BaconShell *
bacon_shell_new(BaconFlags flags)
{
    BaconShell *self;
    BaconShellPrivate *priv;
    gchar *history_path;
    gchar *config_path;
    gchar *func_dir;

    self = g_object_new(BACON_TYPE_SHELL,
                         "flags", (guint)flags,
                         NULL);
    priv = bacon_shell_get_instance_private(self);

    /* Create sub-objects */
    priv->env = bacon_environment_new();
    priv->config = bacon_config_new();

    /* Load config from XDG path */
    config_path = g_build_filename(g_get_user_config_dir(),
                                    "bacon", "config", NULL);
    {
        GError *err = NULL;

        bacon_config_load(priv->config, config_path, &err);
        if (err != NULL) {
            g_warning("Failed to load config: %s", err->message);
            g_error_free(err);
        }
    }
    g_free(config_path);

    /* History */
    history_path = g_build_filename(g_get_home_dir(),
                                     ".bacon", "history", NULL);
    priv->history = bacon_history_new(
        history_path,
        bacon_config_get_history_size(priv->config));
    g_free(history_path);

    {
        GError *err = NULL;

        bacon_history_load(priv->history, &err);
        if (err != NULL) {
            g_warning("Failed to load history: %s", err->message);
            g_error_free(err);
        }
    }

    priv->job_manager = bacon_job_manager_new();
    priv->module_manager = bacon_module_manager_new();
    priv->parser = bacon_parser_new(self);
    priv->in_input_filter = FALSE;
    priv->unbound_error = FALSE;
    priv->did_shutdown = FALSE;
    priv->main_loop = g_main_loop_new(NULL, FALSE);

    /* Bridge core signals into the module hook chains. */
    g_signal_connect(priv->env, "variable-changed",
                     G_CALLBACK(on_env_variable_changed), self);
    g_signal_connect(priv->job_manager, "job-started",
                     G_CALLBACK(on_job_started), self);
    g_signal_connect(priv->job_manager, "job-finished",
                     G_CALLBACK(on_job_finished), self);
    g_signal_connect(priv->job_manager, "job-stopped",
                     G_CALLBACK(on_job_stopped), self);

    /* Default function directories */
    func_dir = g_build_filename(g_get_home_dir(),
                                 ".bacon", "functions", NULL);
    g_ptr_array_add(priv->function_dirs, func_dir);

    return self;
}

/* ---- Alias management ---- */

const gchar *
bacon_shell_get_alias(BaconShell   *self,
                      const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_shell_get_instance_private(self);

    return g_hash_table_lookup(priv->aliases, name);
}

void
bacon_shell_set_alias(BaconShell   *self,
                      const gchar *name,
                      const gchar *value)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_replace(priv->aliases, g_strdup(name), g_strdup(value));
}

void
bacon_shell_remove_alias(BaconShell   *self,
                         const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(name != NULL);

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_remove(priv->aliases, name);
}

gboolean
bacon_shell_has_alias(BaconShell   *self,
                      const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), FALSE);
    g_return_val_if_fail(name != NULL, FALSE);

    priv = bacon_shell_get_instance_private(self);

    return g_hash_table_contains(priv->aliases, name);
}

void
bacon_shell_clear_aliases(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_remove_all(priv->aliases);
}

void
bacon_shell_foreach_alias(BaconShell *self,
                          GHFunc      func,
                          gpointer    user_data)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(func != NULL);

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_foreach(priv->aliases, func, user_data);
}

void
bacon_shell_report_unbound_variable(BaconShell  *self,
                                    const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    g_printerr("bacon: %s: unbound variable\n",
               name != NULL ? name : "");
    priv->unbound_error = TRUE;
}

BaconCommand *
bacon_shell_get_builtin(BaconShell  *self,
                        const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_shell_get_instance_private(self);

    return g_hash_table_lookup(priv->builtins, name);
}

void
bacon_shell_foreach_builtin(BaconShell *self,
                             GHFunc      func,
                             gpointer    user_data)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(func != NULL);

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_foreach(priv->builtins, func, user_data);
}

/* ---- Builtin management ---- */

void
bacon_shell_register_builtin(BaconShell   *self,
                              const gchar *name,
                              BaconCommand *command)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(BACON_IS_COMMAND(command));

    priv = bacon_shell_get_instance_private(self);

    g_hash_table_replace(priv->builtins, g_strdup(name),
                          g_object_ref(command));
}

/* ---- Command lookup ---- */

gboolean
bacon_shell_has_function(BaconShell *self, const gchar *name)
{
	BaconShellPrivate *priv;

	g_return_val_if_fail(BACON_IS_SHELL(self), FALSE);
	g_return_val_if_fail(name != NULL, FALSE);
	priv = bacon_shell_get_instance_private(self);
	return g_hash_table_contains(priv->shell_funcs, name);
}

/**
 * is_runnable_file:
 * @path: a filesystem path
 *
 * True for an executable regular file.  Directories are executable
 * (searchable) so G_FILE_TEST_IS_EXECUTABLE alone is not enough —
 * matching `which` and bash, a directory on PATH must not shadow a
 * later binary of the same name.
 */
static gboolean
is_runnable_file(const gchar *path)
{
    return g_file_test(path, G_FILE_TEST_IS_EXECUTABLE)
        && g_file_test(path, G_FILE_TEST_IS_REGULAR);
}

/**
 * ensure_path_dirs:
 * @priv: shell private data
 *
 * Rebuilds the cached PATH split if PATH has changed.  Splitting on
 * every lookup was the cost of an uncached search; the command hash
 * sits on top of this so a hit never walks the directories at all.
 */
static void
ensure_path_dirs(BaconShellPrivate *priv)
{
    const gchar *path_env;

    path_env = bacon_environment_get(priv->env, "PATH");
    if (path_env == NULL) {
        g_strfreev(priv->path_dirs);
        priv->path_dirs = NULL;
        g_free(priv->path_dirs_value);
        priv->path_dirs_value = NULL;
        return;
    }

    if (priv->path_dirs != NULL
        && priv->path_dirs_value != NULL
        && strcmp(priv->path_dirs_value, path_env) == 0)
        return;

    g_strfreev(priv->path_dirs);
    g_free(priv->path_dirs_value);
    priv->path_dirs_value = g_strdup(path_env);
    priv->path_dirs = g_strsplit(path_env, ":", -1);
}

/**
 * ensure_path_command_names:
 * @priv: shell private data
 *
 * Builds the cached list of executable basenames on PATH.  Tab
 * completion used to readdir+stat every PATH directory on every Tab;
 * this walk happens once per PATH value.
 */
static void
ensure_path_command_names(BaconShellPrivate *priv)
{
    GHashTable *seen;
    gchar **p;

    if (priv->path_command_names != NULL)
        return;

    ensure_path_dirs(priv);
    priv->path_command_names = g_ptr_array_new_with_free_func(g_free);
    if (priv->path_dirs == NULL)
        return;

    seen = g_hash_table_new(g_str_hash, g_str_equal);

    for (p = priv->path_dirs; *p != NULL; p++) {
        DIR *dir;
        const gchar *dir_name;

        /* Empty PATH entries mean the current directory, matching
         * find_in_path() and `which`.  Skipping them dropped cwd
         * executables from Tab / "did you mean?". */
        dir_name = (**p != '\0') ? *p : ".";
        dir = opendir(dir_name);
        if (dir == NULL)
            continue;

        for (;;) {
            struct dirent *ent;
            gchar *full;
            gchar *name;

            ent = readdir(dir);
            if (ent == NULL)
                break;

            if (ent->d_name[0] == '.')
                continue;

#ifdef DT_DIR
            /* Skip types that cannot be a runnable command without a
             * stat.  DT_LNK and DT_UNKNOWN still need is_runnable_file. */
            if (ent->d_type == DT_DIR || ent->d_type == DT_FIFO ||
                ent->d_type == DT_SOCK || ent->d_type == DT_CHR ||
                ent->d_type == DT_BLK)
                continue;
#endif

            if (g_hash_table_contains(seen, ent->d_name))
                continue;

            full = g_build_filename(dir_name, ent->d_name, NULL);
            if (!is_runnable_file(full)) {
                g_free(full);
                continue;
            }
            g_free(full);

            name = g_strdup(ent->d_name);
            g_hash_table_add(seen, name);
            g_ptr_array_add(priv->path_command_names, name);
        }

        closedir(dir);
    }

    g_hash_table_destroy(seen);
}

/**
 * find_in_path:
 * @self: the shell (owns the command hash and PATH cache)
 * @name: a command name
 *
 * Searches for @name on PATH, using and updating the command hash.
 * Names containing `/` are checked directly and never hashed.
 *
 * Returns: (transfer full) (nullable): the full path, or %NULL.
 */
static gchar *
find_in_path(BaconShell   *self,
             const gchar *name)
{
    BaconShellPrivate *priv;
    const gchar *cached;
    gchar **p;
    gchar *result;

    priv = bacon_shell_get_instance_private(self);

    /* If name contains a /, treat it as a path.  bash does not hash
     * these; hashing `/bin/ls` as `ls` would lie about how it was
     * spelled, and hashing it under the full string is pointless. */
    if (strchr(name, '/') != NULL) {
        if (is_runnable_file(name))
            return g_strdup(name);
        return NULL;
    }

    cached = g_hash_table_lookup(priv->command_hash, name);
    if (cached != NULL) {
        /* The hashed file may have been deleted; forget it and
         * fall through to a real PATH walk. */
        if (is_runnable_file(cached))
            return g_strdup(cached);
        g_hash_table_remove(priv->command_hash, name);
    }

    ensure_path_dirs(priv);
    if (priv->path_dirs == NULL)
        return NULL;

    result = NULL;
    for (p = priv->path_dirs; *p != NULL; p++) {
        const gchar *dir;
        gchar *full;

        /* Empty PATH entries mean the current directory, matching
         * the `which` builtin and bash.  g_build_filename("", name)
         * would produce /name. */
        dir = (**p != '\0') ? *p : ".";
        full = g_build_filename(dir, name, NULL);
        if (is_runnable_file(full)) {
            result = full;
            break;
        }
        g_free(full);
    }

    if (result != NULL)
        g_hash_table_replace(priv->command_hash,
                             g_strdup(name),
                             g_strdup(result));

    return result;
}

BaconExecutable *
bacon_shell_lookup_command(BaconShell   *self,
                           const gchar *name)
{
    BaconShellPrivate *priv;
    BaconCommand *builtin;
    gchar *path;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_shell_get_instance_private(self);

    /* 1. Check builtins */
    builtin = g_hash_table_lookup(priv->builtins, name);
    if (builtin != NULL) {
        return BACON_EXECUTABLE(g_object_ref(builtin));
    }

    /*
     * Function-directory lookup is not implemented.  The directory
     * list is still populated (~/.bacon/functions) so a future
     * resolver can use it, but stating every name there on every
     * lookup was a syscall that never produced a command.  `which`
     * already documents that this resolver is not reported.
     */

    /* 2. Search PATH for external command (hashed after the first hit) */
    path = find_in_path(self, name);
    if (path != NULL) {
        BaconExternalCommand *ext;

        ext = bacon_external_command_new(path);
        g_free(path);

        return BACON_EXECUTABLE(ext);
    }

    return NULL;
}

gchar *
bacon_shell_find_in_path(BaconShell   *self,
                         const gchar *name)
{
    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    return find_in_path(self, name);
}

const gchar *
bacon_shell_hash_lookup(BaconShell   *self,
                        const gchar *name)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_shell_get_instance_private(self);
    return g_hash_table_lookup(priv->command_hash, name);
}

void
bacon_shell_hash_clear(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);
    g_hash_table_remove_all(priv->command_hash);
}

guint
bacon_shell_hash_size(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), 0);

    priv = bacon_shell_get_instance_private(self);
    return g_hash_table_size(priv->command_hash);
}

void
bacon_shell_hash_foreach(BaconShell *self,
                         GHFunc      func,
                         gpointer    user_data)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(func != NULL);

    priv = bacon_shell_get_instance_private(self);
    g_hash_table_foreach(priv->command_hash, func, user_data);
}

GPtrArray *
bacon_shell_list_path_commands(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);
    ensure_path_command_names(priv);
    return priv->path_command_names;
}

/* ---- Line execution ---- */

/**
 * expand_alias:
 * @priv: shell private data
 * @text: the input line
 *
 * Checks if the first word of @text is an alias and expands it.
 *
 * Returns: (transfer full): the expanded line.  Free with g_free().
 */
static gchar *
expand_alias(BaconShellPrivate *priv, const gchar *text)
{
    GString *out;
    const gchar *p;
    gboolean in_single_quote;
    gboolean in_double_quote;
    gboolean at_cmd_pos;

    /* Skip leading whitespace */
    while (*text == ' ' || *text == '\t')
        text++;

    if (*text == '\0')
        return g_strdup(text);

    /* No aliases defined: the scan cannot rewrite anything.  Keep the
     * leading-whitespace strip above so this matches the slow path. */
    if (g_hash_table_size(priv->aliases) == 0)
        return g_strdup(text);

    out = g_string_sized_new(strlen(text));
    p = text;
    in_single_quote = FALSE;
    in_double_quote = FALSE;
    at_cmd_pos = TRUE;

    /*
     * An alias is expanded wherever a word sits in *command position*:
     * the start of the line, or just after an unquoted ';', '|', '||',
     * '&&' or '&'.  This used to expand only the very first word of the
     * whole line, so `echo hi | ccount` never expanded ccount and died
     * with "command not found" while `ccount file` worked.
     *
     * Quote state is tracked for the same reason the variable, tilde and
     * brace expanders track it: this runs before tokenisation, and a
     * word inside '...' or "..." is not in command position and must be
     * copied through untouched.
     */
    while (*p != '\0') {
        if (*p == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            g_string_append_c(out, *p);
            p++;
            at_cmd_pos = FALSE;
            continue;
        }

        if (*p == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            g_string_append_c(out, *p);
            p++;
            at_cmd_pos = FALSE;
            continue;
        }

        if (in_single_quote || in_double_quote) {
            g_string_append_c(out, *p);
            p++;
            continue;
        }

        if (*p == ' ' || *p == '\t') {
            g_string_append_c(out, *p);
            p++;
            continue;
        }

        if (*p == ';' || *p == '|' || *p == '&') {
            g_string_append_c(out, *p);
            p++;
            at_cmd_pos = TRUE;
            continue;
        }

        if (at_cmd_pos) {
            const gchar *word_end;
            gchar *word;
            const gchar *alias_val;

            word_end = p;
            while (*word_end != '\0' && *word_end != ' ' &&
                   *word_end != '\t' && *word_end != ';' &&
                   *word_end != '|' && *word_end != '&' &&
                   *word_end != '\'' && *word_end != '"')
                word_end++;

            word = g_strndup(p, (gsize)(word_end - p));
            alias_val = g_hash_table_lookup(priv->aliases, word);

            if (alias_val != NULL)
                g_string_append(out, alias_val);
            else
                g_string_append(out, word);

            g_free(word);
            p = word_end;
            at_cmd_pos = FALSE;
            continue;
        }

        g_string_append_c(out, *p);
        p++;
    }

    return g_string_free(out, FALSE);
}

/* ---- Variable assignment detection ---- */

/**
 * try_variable_assignment:
 * @priv: shell private data
 * @text: the (expanded) input line
 *
 * Checks if the input is a simple variable assignment (NAME=value).
 * If so, sets the variable in the shell environment and returns %TRUE.
 */
/**
 * strip_shell_value:
 * @p: pointer into the source string (advanced past quotes)
 * @end: one past the last character of the source string
 *
 * Reads a shell value respecting double-quote, single-quote, and
 * backslash escaping.  Returns a newly-allocated unquoted string.
 */
static gchar *
strip_shell_value(const gchar **pp, const gchar *end)
{
    GString *val;
    const gchar *p;

    val = g_string_new(NULL);
    p = *pp;

    while (p < end) {
        if (*p == '"') {
            p++;
            while (p < end && *p != '"') {
                if (*p == '\\' && (p + 1) < end) {
                    p++;
                    g_string_append_c(val, *p);
                } else {
                    g_string_append_c(val, *p);
                }
                p++;
            }
            if (p < end)
                p++;
        } else if (*p == '\'') {
            p++;
            while (p < end && *p != '\'') {
                g_string_append_c(val, *p);
                p++;
            }
            if (p < end)
                p++;
        } else if (*p == '\\' && (p + 1) < end) {
            p++;
            g_string_append_c(val, *p);
            p++;
        } else if (*p == ';' || *p == '\n' || *p == '&' || *p == '|' ||
                   *p == ' ' || *p == '\t') {
            /*
             * An unquoted separator ends the value.  This used to run to
             * the end of the whole line, so `FOO=bar; echo hi` parsed as
             * one assignment whose value was "bar; echo hi" -- the echo
             * never ran, and `PATH=... make` was a silent no-op.
             */
            break;
        } else {
            g_string_append_c(val, *p);
            p++;
        }
    }

    *pp = p;
    return g_string_free(val, FALSE);
}

/**
 * parse_array_literal:
 * @p: pointer positioned after the opening '('
 * @end: one past the last character of the source string
 *
 * Parses space-separated values inside (...) and returns them
 * as a #GPtrArray of strings.  Handles quoting.
 *
 * Returns: (transfer full): a new #GPtrArray, or %NULL on syntax error
 */
static GPtrArray *
parse_array_literal(const gchar *p, const gchar *end)
{
    GPtrArray *elems;

    elems = g_ptr_array_new_with_free_func(g_free);

    while (p < end) {
        /* Skip whitespace */
        while (p < end && (*p == ' ' || *p == '\t'))
            p++;

        if (p >= end || *p == ')')
            break;

        /* Read one element */
        {
            GString *elem;

            elem = g_string_new(NULL);
            while (p < end && *p != ')' && *p != ' ' && *p != '\t') {
                if (*p == '"') {
                    p++;
                    while (p < end && *p != '"') {
                        if (*p == '\\' && (p + 1) < end) {
                            p++;
                            g_string_append_c(elem, *p);
                        } else {
                            g_string_append_c(elem, *p);
                        }
                        p++;
                    }
                    if (p < end)
                        p++;
                } else if (*p == '\'') {
                    p++;
                    while (p < end && *p != '\'') {
                        g_string_append_c(elem, *p);
                        p++;
                    }
                    if (p < end)
                        p++;
                } else if (*p == '\\' && (p + 1) < end) {
                    p++;
                    g_string_append_c(elem, *p);
                    p++;
                } else {
                    g_string_append_c(elem, *p);
                    p++;
                }
            }
            g_ptr_array_add(elems, g_string_free(elem, FALSE));
        }
    }

    return elems;
}

/*
 * assignment_remainder:
 *
 * Given a line that begins with one or more `NAME=value` words, return a
 * pointer to whatever follows them (skipping one `;` or newline
 * separator), or %NULL if the line does not begin with an assignment.
 *
 * This runs on the *pre-expansion* text so that the trailing command is
 * re-executed unexpanded and gets to see the variable that was just
 * assigned: `FOO=bar; echo $FOO` must print bar, and it cannot if the
 * whole line was expanded before FOO existed.
 */
static const gchar *
assignment_remainder(const gchar *text)
{
    const gchar *p;
    gboolean     any;

    p = text;
    any = FALSE;

    for (;;) {
        const gchar *word_start;
        const gchar *id_start;

        while (*p == ' ' || *p == '\t')
            p++;

        word_start = p;

        if (!g_ascii_isalpha(*p) && *p != '_')
            break;

        id_start = p;
        while (g_ascii_isalnum(*p) || *p == '_')
            p++;

        /*
         * Not an assignment after all -- this is the command word.  Put
         * the cursor back to the start of it, or the caller would be
         * handed `hi` instead of `echo hi`.
         */
        if (p == id_start || *p != '=') {
            p = word_start;
            break;
        }

        p++; /* skip = */

        /* Walk the value, honouring quotes, up to a separator. */
        while (*p != '\0') {
            if (*p == '\'') {
                p++;
                while (*p != '\0' && *p != '\'')
                    p++;
                if (*p != '\0')
                    p++;
            } else if (*p == '"') {
                p++;
                while (*p != '\0' && *p != '"') {
                    if (*p == '\\' && *(p + 1) != '\0')
                        p++;
                    p++;
                }
                if (*p != '\0')
                    p++;
            } else if (*p == '\\' && *(p + 1) != '\0') {
                p += 2;
            } else if (*p == ' ' || *p == '\t' || *p == ';' ||
                       *p == '\n' || *p == '&' || *p == '|') {
                break;
            } else {
                p++;
            }
        }

        any = TRUE;

        while (*p == ' ' || *p == '\t')
            p++;

        if (*p == ';' || *p == '\n') {
            p++;
            while (*p == ' ' || *p == '\t' || *p == '\n')
                p++;
            break;
        }
    }

    if (!any)
        return NULL;

    return p;
}

static gboolean
try_variable_assignment(BaconShellPrivate *priv, const gchar *text,
                        const gchar **rest, GPtrArray *saved)
{
    const gchar *p;
    const gchar *id_start;
    const gchar *end;
    gchar *name;
    gchar *value;

    p = text;
    end = text + strlen(text);

    while (*p == ' ' || *p == '\t')
        p++;

    /* Must start with alpha or underscore */
    if (!g_ascii_isalpha(*p) && *p != '_')
        return FALSE;

    id_start = p;
    while (g_ascii_isalnum(*p) || *p == '_')
        p++;

    if (p == id_start)
        return FALSE;

    /* name[subscript]=value — array element assignment */
    if (*p == '[') {
        const gchar *bracket_start;
        const gchar *bracket_end;
        gchar *subscript;

        name = g_strndup(id_start, (gsize)(p - id_start));
        bracket_start = p + 1;
        bracket_end = strchr(bracket_start, ']');
        if (bracket_end == NULL || *(bracket_end + 1) != '=') {
            g_free(name);
            return FALSE;
        }
        subscript = g_strndup(bracket_start,
                               (gsize)(bracket_end - bracket_start));
        p = bracket_end + 2; /* skip ]= */

        value = strip_shell_value(&p, end);

        /* Determine if this is an associative or indexed array.
         * If an assoc array with this name already exists, use it.
         * Otherwise treat it as an indexed array. */
        if (bacon_environment_get_assoc(priv->env, name) != NULL) {
            bacon_environment_set_assoc_element(priv->env, name,
                                                 subscript, value);
        } else {
            guint idx;

            idx = (guint)strtoul(subscript, NULL, 10);
            bacon_environment_set_array_element(priv->env, name,
                                                 idx, value);
        }

        if (rest != NULL)
            *rest = p;
        g_free(name);
        g_free(subscript);
        g_free(value);
        return TRUE;
    }

    /* Must be followed by = with no space */
    if (*p != '=')
        return FALSE;

    name = g_strndup(id_start, (gsize)(p - id_start));
    p++;  /* skip = */

    /* name=(val1 val2 val3) — array literal */
    if (*p == '(') {
        GPtrArray *elems;

        p++; /* skip ( */
        elems = parse_array_literal(p, end);
        bacon_environment_set_array(priv->env, name, elems);
        g_ptr_array_unref(elems);
        g_free(name);
        if (rest != NULL)
            *rest = end;
        return TRUE;
    }

    /* Strip surrounding quotes from value if present */
    value = strip_shell_value(&p, end);

    /*
     * Decide what follows the assignment before committing to it.
     *
     * `FOO=bar`            -- a plain assignment, nothing else on the line.
     * `FOO=bar; cmd`       -- a plain assignment, then a separate command.
     * `FOO=bar cmd args`   -- a *prefix*: FOO is set for cmd only, and
     *                        must be restored afterwards.
     *
     * All three used to be swallowed whole, so none of the commands ran.
     */
    {
        const gchar *after;
        gboolean     is_prefix;

        after = p;
        while (*after == ' ' || *after == '\t')
            after++;

        if (*after == ';' || *after == '\n') {
            after++;
            while (*after == ' ' || *after == '\t' || *after == '\n')
                after++;
            is_prefix = FALSE;
        } else {
            is_prefix = (*after != '\0');
        }

        /* Remember the old value so a prefix assignment can be undone.
         * Stride is name, old-value, was-exported ("1" or NULL).  A
         * prefix is exported to the command (POSIX) even if the
         * variable was not previously marked for export. */
        if (is_prefix && saved != NULL) {
            const gchar *old_value;

            old_value = bacon_environment_get(priv->env, name);
            g_ptr_array_add(saved, g_strdup(name));
            g_ptr_array_add(saved, old_value != NULL
                            ? g_strdup(old_value) : NULL);
            g_ptr_array_add(saved,
                            bacon_environment_is_exported(priv->env, name)
                            ? g_strdup("1") : NULL);
        }

        bacon_environment_set(priv->env, name, value);

        /* allexport (set -a): auto-export every variable assignment.
         * A prefix assignment is exported for the duration of the
         * command even without -a, so fork/execve sees it. */
        if (is_prefix || (priv->flags & BACON_FLAG_ALLEXPORT))
            bacon_environment_export(priv->env, name);

        g_free(name);
        g_free(value);

        if (rest != NULL)
            *rest = after;

        /*
         * A prefix may carry several assignments: `A=1 B=2 cmd`.  Peel
         * them off one at a time so each is saved for restoration.
         */
        if (is_prefix && rest != NULL) {
            const gchar *more = after;

            if (try_variable_assignment(priv, more, rest, saved))
                return TRUE;
        }

        return TRUE;
    }
}

/* ---- C expression REPL ---- */

/* ---- C type keyword detection ---- */

static const gchar *c_type_keywords[] = {
    "int", "char", "short", "long", "float", "double", "void",
    "unsigned", "signed", "const", "static", "volatile",
    "register", "extern", "struct", "union", "enum", "typedef",
    "gchar", "gint", "guint", "gboolean", "gdouble", "gfloat",
    "glong", "gulong", "gsize", "gssize", "gpointer",
    "gconstpointer", "gint8", "guint8", "gint16", "guint16",
    "gint32", "guint32", "gint64", "guint64",
    "size_t", "ssize_t", "off_t", "pid_t", "uid_t", "gid_t",
    "FILE",
    NULL
};

/**
 * is_c_type_start:
 * @text: the input line
 *
 * Checks if the line starts with a C type keyword or GObject type
 * pattern (G followed by uppercase letter).
 *
 * Returns: %TRUE if the line looks like a C declaration
 */
static gboolean
is_c_type_start(const gchar *text)
{
    const gchar *p;
    guint i;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* GObject types: G followed by uppercase (GList, GString, etc.) */
    if (p[0] == 'G' && g_ascii_isupper(p[1])) {
        /* Make sure it's not a shell command — need space or * after type */
        const gchar *s = p + 2;
        while (g_ascii_isalnum(*s) || *s == '_')
            s++;
        if (*s == ' ' || *s == '\t' || *s == '*')
            return TRUE;
    }

    /* Check against known C type keywords */
    for (i = 0; c_type_keywords[i] != NULL; i++) {
        gsize len;

        len = strlen(c_type_keywords[i]);
        if (strncmp(p, c_type_keywords[i], len) == 0 &&
            !g_ascii_isalnum(p[len]) && p[len] != '_')
        {
            return TRUE;
        }
    }

    return FALSE;
}

/**
 * is_c_declaration:
 * @text: the (expanded) input line
 * @c_code: (out): the C code portion (caller must free)
 * @rest: (out) (nullable): the rest of the pipeline after |
 *
 * Checks if the line starts with a C type keyword and extracts
 * the C code portion (preserving semicolons as C, not shell
 * separators).  Splits at the first top-level | for piping.
 *
 * Returns: %TRUE if it looks like a C declaration line
 */
static gboolean
is_c_declaration(const gchar *text, gchar **c_code, gchar **rest)
{
    const gchar *scan;
    int paren_depth;
    int brace_depth;
    gboolean in_dquote;
    gboolean in_squote;

    if (!is_c_type_start(text))
        return FALSE;

    /* Find the first top-level | to split C code from pipeline rest */
    scan = text;
    paren_depth = 0;
    brace_depth = 0;
    in_dquote = FALSE;
    in_squote = FALSE;

    while (*scan != '\0') {
        if (!in_squote && *scan == '\\' && *(scan + 1) != '\0') {
            scan += 2;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '\'') {
            in_squote = TRUE;
            scan++;
            continue;
        }
        if (in_squote && *scan == '\'') {
            in_squote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '"') {
            in_dquote = TRUE;
            scan++;
            continue;
        }
        if (in_dquote && *scan == '"') {
            in_dquote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote) {
            if (*scan == '(')
                paren_depth++;
            else if (*scan == ')')
                paren_depth--;
            else if (*scan == '{')
                brace_depth++;
            else if (*scan == '}')
                brace_depth--;
            else if (*scan == '|' && paren_depth == 0 &&
                     brace_depth == 0 && *(scan + 1) != '|') {
                *c_code = g_strstrip(g_strndup(text,
                                     (gsize)(scan - text)));
                *rest = g_strstrip(g_strdup(scan + 1));
                return TRUE;
            }
        }
        scan++;
    }

    /* No pipe — entire line is C code */
    *c_code = g_strstrip(g_strdup(text));
    *rest = NULL;
    return TRUE;
}

/**
 * is_c_expression:
 * @text: the (expanded) input line
 * @c_expr: (out): the C expression portion (caller must free)
 * @rest: (out) (nullable): the rest of the pipeline after |
 *
 * Checks if the input looks like a C function call expression.
 * The heuristic: starts with an identifier immediately followed by '('.
 *
 * Returns: %TRUE if it looks like a C expression
 */
static gboolean
is_c_expression(const gchar *text, gchar **c_expr, gchar **rest)
{
    const gchar *p;
    const gchar *id_start;
    gchar *word;
    gboolean is_keyword;
    const gchar *scan;
    int paren_depth;
    gboolean in_dquote;
    gboolean in_squote;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Must start with identifier character */
    if (!g_ascii_isalpha(*p) && *p != '_')
        return FALSE;

    id_start = p;
    while (g_ascii_isalnum(*p) || *p == '_')
        p++;

    /* Must be immediately followed by ( */
    if (*p != '(')
        return FALSE;

    /* Reject shell keywords */
    word = g_strndup(id_start, (gsize)(p - id_start));
    is_keyword = (g_strcmp0(word, "if") == 0 ||
                  g_strcmp0(word, "then") == 0 ||
                  g_strcmp0(word, "else") == 0 ||
                  g_strcmp0(word, "elif") == 0 ||
                  g_strcmp0(word, "fi") == 0 ||
                  g_strcmp0(word, "while") == 0 ||
                  g_strcmp0(word, "do") == 0 ||
                  g_strcmp0(word, "done") == 0 ||
                  g_strcmp0(word, "for") == 0 ||
                  g_strcmp0(word, "case") == 0 ||
                  g_strcmp0(word, "esac") == 0 ||
                  g_strcmp0(word, "until") == 0 ||
                  g_strcmp0(word, "function") == 0 ||
                  g_strcmp0(word, "test") == 0);
    g_free(word);

    if (is_keyword)
        return FALSE;

    /*
     * Reject shell function definitions: name() { ... }
     * Empty parens followed by { is a function def, not a C call.
     */
    if (*(p + 1) == ')') {
        const gchar *after;

        after = p + 2;
        while (*after == ' ' || *after == '\t')
            after++;
        if (*after == '{')
            return FALSE;
    }

    /* Verify there is a matching close paren somewhere */
    {
        const gchar *check;
        int depth;

        check = p + 1;
        depth = 1;

        while (*check != '\0' && depth > 0) {
            if (*check == '(')
                depth++;
            else if (*check == ')')
                depth--;
            else if (*check == '"') {
                check++;
                while (*check != '\0' && *check != '"') {
                    if (*check == '\\' && *(check + 1) != '\0')
                        check++;
                    check++;
                }
            } else if (*check == '\'') {
                check++;
                while (*check != '\0' && *check != '\'')
                    check++;
            }
            if (depth > 0 && *check != '\0')
                check++;
        }

        if (depth != 0)
            return FALSE;
    }

    /*
     * Find the first top-level | (not inside parens or quotes)
     * to split the C expression from the rest of the pipeline.
     */
    scan = text;
    paren_depth = 0;
    in_dquote = FALSE;
    in_squote = FALSE;

    while (*scan != '\0') {
        if (!in_squote && *scan == '\\' && *(scan + 1) != '\0') {
            scan += 2;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '\'') {
            in_squote = TRUE;
            scan++;
            continue;
        }
        if (in_squote && *scan == '\'') {
            in_squote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '"') {
            in_dquote = TRUE;
            scan++;
            continue;
        }
        if (in_dquote && *scan == '"') {
            in_dquote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote) {
            if (*scan == '(')
                paren_depth++;
            else if (*scan == ')')
                paren_depth--;
            else if (*scan == '|' && paren_depth == 0 &&
                     *(scan + 1) != '|') {
                /* Found top-level pipe */
                *c_expr = g_strstrip(g_strndup(text, (gsize)(scan - text)));
                *rest = g_strstrip(g_strdup(scan + 1));
                return TRUE;
            }
        }
        scan++;
    }

    /* No pipe — entire thing is C expression */
    *c_expr = g_strstrip(g_strdup(text));
    *rest = NULL;
    return TRUE;
}

/* ---- C source compilation (shared backend) ---- */

#define BACON_C_HEADERS \
    "/* Auto-generated by bacon */\n" \
    "#include <glib.h>\n" \
    "#include <glib-object.h>\n" \
    "#include <gio/gio.h>\n" \
    "#include <stdio.h>\n" \
    "#include <stdlib.h>\n" \
    "#include <string.h>\n" \
    "#include <math.h>\n" \
    "#include <unistd.h>\n"

/**
 * compile_c_source:
 * @source_code: complete C source code to compile
 *
 * Compiles the given C source code and returns the path to the
 * compiled binary.  Results are cached by source hash.
 *
 * Returns: (transfer full) (nullable): path to the compiled binary,
 *     or %NULL on compilation failure.
 */
static gchar *
compile_c_source_full(const gchar *source_code, gboolean quiet)
{
    gchar *cache_dir;
    GChecksum *checksum;
    const gchar *hash;
    gchar *binary_path;
    gchar *source_path;
    gchar *compile_cmd;
    gchar *std_err;
    gint exit_status;
    GError *err = NULL;
    gchar *argv[4];
    gboolean ok;

    /* Cache in ~/.cache/bacon/c-eval/ */
    cache_dir = g_build_filename(g_get_user_cache_dir(),
                                  "bacon", "c-eval", NULL);
    g_mkdir_with_parents(cache_dir, 0755);

    /* Hash the source for cache key */
    checksum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(checksum, (const guchar *)source_code, -1);
    hash = g_checksum_get_string(checksum);

    binary_path = g_build_filename(cache_dir, hash, NULL);
    source_path = g_strdup_printf("%s.c", binary_path);

    /* Check if cached binary exists */
    if (g_file_test(binary_path, G_FILE_TEST_IS_EXECUTABLE)) {
        g_checksum_free(checksum);
        g_free(cache_dir);
        g_free(source_path);
        return binary_path;
    }

    if (!g_file_set_contents(source_path, source_code, -1, &err)) {
        if (!quiet)
            g_warning("bacon: failed to write C source: %s", err->message);
        g_error_free(err);
        g_free(source_path);
        g_free(binary_path);
        g_free(cache_dir);
        g_checksum_free(checksum);
        return NULL;
    }

    /* Compile with GLib and math */
    compile_cmd = g_strdup_printf(
        "gcc -std=gnu89 -O2 "
        "$(pkg-config --cflags --libs glib-2.0 gobject-2.0 gio-2.0) "
        "-lm -o '%s' '%s' 2>&1",
        binary_path, source_path);

    std_err = NULL;
    err = NULL;
    argv[0] = "/bin/sh";
    argv[1] = "-c";
    argv[2] = compile_cmd;
    argv[3] = NULL;

    ok = g_spawn_sync(NULL, argv, NULL,
                       G_SPAWN_SEARCH_PATH,
                       NULL, NULL,
                       &std_err, NULL,
                       &exit_status, &err);

    if (!ok || !g_spawn_check_wait_status(exit_status, NULL)) {
        if (!quiet && std_err != NULL && std_err[0] != '\0')
            g_printerr("%s", std_err);
        g_free(std_err);
        g_free(compile_cmd);
        g_free(source_path);
        g_free(binary_path);
        g_free(cache_dir);
        g_checksum_free(checksum);
        g_clear_error(&err);
        return NULL;
    }

    g_free(std_err);
    g_free(compile_cmd);
    g_free(source_path);
    g_free(cache_dir);
    g_checksum_free(checksum);

    return binary_path;
}

static gchar *
compile_c_source(const gchar *source_code)
{
    return compile_c_source_full(source_code, FALSE);
}

static gchar *
compile_c_source_quiet(const gchar *source_code)
{
    return compile_c_source_full(source_code, TRUE);
}

/**
 * compile_c_expression:
 * @expr: a single C expression (e.g. "g_print(\"hello\")")
 *
 * Wraps the expression in main() and compiles it.
 */
static gchar *
compile_c_expression(const gchar *expr)
{
    gchar *source;
    gchar *result;

    source = g_strdup_printf(
        BACON_C_HEADERS
        "\n"
        "int main(int argc, char **argv) {\n"
        "    (void)argc; (void)argv;\n"
        "    %s;\n"
        "    return 0;\n"
        "}\n", expr);

    result = compile_c_source(source);
    g_free(source);
    return result;
}

/* ---- C promotion operator (<-) ---- */

/*
 * compile_c_promotion:
 *
 * Multi-attempt compilation for the <- operator.  We try arithmetic
 * types first (using a runtime truncation test to distinguish integer
 * from floating-point), then fall back to string/pointer output.
 *
 * This avoids __builtin_choose_expr cross-type constraint violations
 * (e.g. float-to-pointer casts in non-selected branches).
 */
static gchar *
compile_c_promotion(const gchar *expr)
{
    gchar *source;
    gchar *result;

    /*
     * Attempt 1: arithmetic types (int, float, double, unsigned, etc.)
     *
     * The (double)_v cast is a constraint violation for pointer types,
     * so this attempt correctly fails for pointers.  At runtime we use
     * a truncation test to pick integer vs floating-point formatting.
     */
    source = g_strdup_printf(
        BACON_C_HEADERS
        "\n"
        "int main(int argc, char **argv) {\n"
        "    __typeof__(%s) _v;\n"
        "    (void)argc; (void)argv;\n"
        "    _v = (%s);\n"
        "    if ((__typeof__(_v))1.5 == (__typeof__(_v))1) {\n"
        "        if ((__typeof__(_v))-1 > (__typeof__(_v))0)\n"
        "            printf(\"%%llu\\n\", (unsigned long long)_v);\n"
        "        else\n"
        "            printf(\"%%lld\\n\", (long long)_v);\n"
        "    } else {\n"
        "        printf(\"%%g\\n\", (double)_v);\n"
        "    }\n"
        "    return 0;\n"
        "}\n", expr, expr);

    result = compile_c_source_quiet(source);
    g_free(source);
    if (result != NULL)
        return result;

    /* Attempt 2: string / pointer fallback */
    source = g_strdup_printf(
        BACON_C_HEADERS
        "\n"
        "int main(int argc, char **argv) {\n"
        "    const char *_s;\n"
        "    (void)argc; (void)argv;\n"
        "    _s = (const char *)(%s);\n"
        "    if (_s) fputs(_s, stdout);\n"
        "    fputc('\\n', stdout);\n"
        "    return 0;\n"
        "}\n", expr);

    result = compile_c_source(source);
    g_free(source);
    return result;
}

static gboolean
try_c_promotion(BaconShell        *self,
                BaconShellPrivate *priv,
                const gchar       *text,
                gint              *exit_code)
{
    const gchar *p;
    const gchar *arrow;
    gchar *var_name = NULL;
    gchar *expr;
    gchar *binary;

    (void)self;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Find the <- operator */
    arrow = strstr(p, "<-");
    if (arrow == NULL)
        return FALSE;

    /* Make sure <- is not inside quotes */
    {
        const gchar *q;
        gboolean in_sq = FALSE;
        gboolean in_dq = FALSE;

        for (q = p; q < arrow; q++) {
            if (*q == '\'' && !in_dq)
                in_sq = !in_sq;
            else if (*q == '"' && !in_sq)
                in_dq = !in_dq;
            else if (*q == '\\' && !in_sq && *(q + 1) != '\0')
                q++;
        }
        if (in_sq || in_dq)
            return FALSE;
    }

    /* Check for VAR <- EXPR form */
    if (arrow > p) {
        const gchar *id_start;
        const gchar *id_end;

        id_start = p;
        id_end = arrow;

        while (id_end > id_start &&
               (*(id_end - 1) == ' ' || *(id_end - 1) == '\t'))
            id_end--;

        if (id_end > id_start) {
            const gchar *v;

            if (!g_ascii_isalpha(*id_start) && *id_start != '_')
                return FALSE;

            for (v = id_start + 1; v < id_end; v++) {
                if (!g_ascii_isalnum(*v) && *v != '_')
                    return FALSE;
            }

            var_name = g_strndup(id_start, (gsize)(id_end - id_start));
        }
    }

    /* Extract expression after <- */
    {
        const gchar *expr_start;
        gsize len;

        expr_start = arrow + 2;
        while (*expr_start == ' ' || *expr_start == '\t')
            expr_start++;

        if (*expr_start == '\0') {
            g_free(var_name);
            return FALSE;
        }

        len = strlen(expr_start);
        while (len > 0 &&
               (expr_start[len - 1] == ' ' ||
                expr_start[len - 1] == '\t' ||
                expr_start[len - 1] == '\n'))
            len--;

        expr = g_strndup(expr_start, len);
    }

    binary = compile_c_promotion(expr);
    g_free(expr);

    if (binary == NULL) {
        g_free(var_name);
        *exit_code = 1;
        return TRUE;
    }

    if (var_name != NULL) {
        /* VAR <- EXPR: capture stdout into variable */
        gchar *std_out = NULL;
        gchar *child_argv[2];
        gboolean ok;
        gint status = 0;
        GError *err = NULL;

        child_argv[0] = binary;
        child_argv[1] = NULL;

        ok = g_spawn_sync(NULL, child_argv, NULL,
                            0, NULL, NULL,
                            &std_out, NULL,
                            &status, &err);

        if (ok && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            if (std_out != NULL) {
                gsize slen;

                slen = strlen(std_out);
                while (slen > 0 && std_out[slen - 1] == '\n')
                    std_out[--slen] = '\0';
            }
            bacon_environment_set(priv->env, var_name,
                                    std_out != NULL ? std_out : "");
            *exit_code = 0;
        } else {
            if (err != NULL) {
                g_printerr("bacon: <- failed: %s\n", err->message);
                g_error_free(err);
            }
            *exit_code = 1;
        }

        g_free(std_out);
    } else {
        /* <- EXPR: run directly, stdout goes to terminal */
        pid_t pid;

        pid = fork();
        if (pid == 0) {
            execl(binary, binary, (char *)NULL);
            _exit(BACON_EXIT_NOT_FOUND);
        } else if (pid > 0) {
            int wstatus;

            waitpid(pid, &wstatus, 0);
            if (WIFEXITED(wstatus))
                *exit_code = WEXITSTATUS(wstatus);
            else
                *exit_code = 1;
        } else {
            g_printerr("bacon: fork failed: %s\n", g_strerror(errno));
            *exit_code = 1;
        }
    }

    g_free(binary);
    g_free(var_name);
    return TRUE;
}

/* ---- File-scope detection for C region compilation ---- */

/**
 * count_braces:
 *
 * Adjusts @depth by counting { and } in @line, respecting
 * string and character literals.
 */
static void
count_braces(const gchar *line, int *depth)
{
    const gchar *s;

    for (s = line; *s != '\0'; s++) {
        if (*s == '"') {
            s++;
            while (*s != '\0' && *s != '"') {
                if (*s == '\\' && *(s + 1) != '\0')
                    s++;
                s++;
            }
            if (*s == '\0') break;
        } else if (*s == '\'') {
            s++;
            while (*s != '\0' && *s != '\'') {
                if (*s == '\\' && *(s + 1) != '\0')
                    s++;
                s++;
            }
            if (*s == '\0') break;
        } else if (*s == '{') {
            (*depth)++;
        } else if (*s == '}') {
            (*depth)--;
        }
    }
}

/**
 * is_file_scope_line:
 *
 * Returns %TRUE if a C line should be placed at file scope
 * (before main) rather than inside main.  This includes:
 * - preprocessor directives (#include, #define, etc.)
 * - typedef declarations
 * - struct/union/enum definitions (with { body })
 * - function definitions and forward declarations
 */
static gboolean
is_file_scope_line(const gchar *line)
{
    const gchar *p;
    int paren_depth;

    p = line;
    while (*p == ' ' || *p == '\t')
        p++;

    /* C control flow keywords are never file-scope items */
    {
        static const gchar *ctrl[] = {
            "if", "else", "while", "for", "do", "switch",
            "return", "goto", "break", "continue", "case",
            "default", NULL
        };
        guint ci;

        for (ci = 0; ctrl[ci] != NULL; ci++) {
            gsize cl = strlen(ctrl[ci]);

            if (strncmp(p, ctrl[ci], cl) == 0 &&
                !g_ascii_isalnum(p[cl]) && p[cl] != '_')
                return FALSE;
        }
    }

    /* Preprocessor directives */
    if (*p == '#')
        return TRUE;

    /* typedef always goes to file scope */
    if (strncmp(p, "typedef", 7) == 0 &&
        !g_ascii_isalnum(p[7]) && p[7] != '_')
        return TRUE;

    /* struct/union/enum: file scope only if followed by name then { */
    if ((strncmp(p, "struct", 6) == 0 &&
         !g_ascii_isalnum(p[6]) && p[6] != '_') ||
        (strncmp(p, "union", 5) == 0 &&
         !g_ascii_isalnum(p[5]) && p[5] != '_') ||
        (strncmp(p, "enum", 4) == 0 &&
         !g_ascii_isalnum(p[4]) && p[4] != '_'))
    {
        const gchar *s = p;

        /* Skip keyword */
        while (g_ascii_isalpha(*s)) s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Skip optional name */
        if (g_ascii_isalpha(*s) || *s == '_') {
            while (g_ascii_isalnum(*s) || *s == '_') s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* If next is {, it's a type definition → file scope */
        if (*s == '{')
            return TRUE;

        /* Otherwise it's a variable: struct Foo x = ... → main body */
        return FALSE;
    }

    /*
     * Function definition detection:
     * [static|extern|inline|const|volatile] TYPE [*...] NAME ( ... ) [{;]
     *
     * We skip qualifiers and type, find the name, check for (params),
     * then check for { or ; after the closing ).
     */
    {
        const gchar *s = p;

        /* Skip storage-class and qualifier keywords */
        while (1) {
            gboolean matched = FALSE;
            static const gchar *quals[] = {
                "static", "extern", "inline", "const", "volatile", NULL
            };
            guint i;

            for (i = 0; quals[i] != NULL; i++) {
                gsize len = strlen(quals[i]);

                if (strncmp(s, quals[i], len) == 0 &&
                    !g_ascii_isalnum(s[len]) && s[len] != '_')
                {
                    s += len;
                    while (*s == ' ' || *s == '\t') s++;
                    matched = TRUE;
                    break;
                }
            }
            if (!matched)
                break;
        }

        /* Must start with a type identifier */
        if (!g_ascii_isalpha(*s) && *s != '_')
            return FALSE;

        /* Skip compound type: struct/union/enum + name */
        if (strncmp(s, "struct", 6) == 0 ||
            strncmp(s, "union", 5) == 0 ||
            strncmp(s, "enum", 4) == 0)
        {
            while (g_ascii_isalpha(*s)) s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* Skip type name (int, gchar, GList, unsigned long, etc.) */
        if (strncmp(s, "unsigned", 8) == 0 ||
            strncmp(s, "signed", 6) == 0)
        {
            while (g_ascii_isalpha(*s)) s++;
            while (*s == ' ' || *s == '\t') s++;
        }
        while (g_ascii_isalnum(*s) || *s == '_') s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Skip pointer stars */
        while (*s == '*') {
            s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* Now should be at function/variable name */
        if (!g_ascii_isalpha(*s) && *s != '_')
            return FALSE;

        /* Skip name */
        while (g_ascii_isalnum(*s) || *s == '_') s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Function: must have ( after name */
        if (*s != '(')
            return FALSE;

        /* Find matching ) */
        paren_depth = 1;
        s++;
        while (*s != '\0' && paren_depth > 0) {
            if (*s == '(') paren_depth++;
            else if (*s == ')') paren_depth--;
            s++;
        }
        if (paren_depth != 0)
            return FALSE;

        while (*s == ' ' || *s == '\t') s++;

        /* After ): { = body, ; = forward decl, EOL = body on next line */
        if (*s == '{' || *s == ';' || *s == '\0')
            return TRUE;
    }

    return FALSE;
}

/**
 * partition_c_code:
 * @code: accumulated C code from multiple lines
 * @file_scope: (out): receives struct/function/typedef definitions
 * @main_body: (out): receives executable statements for main()
 *
 * Splits accumulated C code into file-scope definitions (placed
 * before main) and main-body statements (placed inside main).
 */
static void
partition_c_code(const gchar *code, GString *file_scope,
                 GString *main_body)
{
    gchar **lines;
    gchar **p;
    gboolean in_file_block;
    int depth;

    lines = g_strsplit(code, "\n", -1);
    in_file_block = FALSE;
    depth = 0;

    for (p = lines; *p != NULL; p++) {
        const gchar *stripped;

        stripped = *p;
        while (*stripped == ' ' || *stripped == '\t')
            stripped++;

        /* Inside a file-scope multi-line block (struct body, func body) */
        if (in_file_block) {
            g_string_append(file_scope, *p);
            g_string_append_c(file_scope, '\n');
            count_braces(stripped, &depth);
            if (depth <= 0) {
                in_file_block = FALSE;
                depth = 0;
            }
            continue;
        }

        if (stripped[0] == '\0')
            continue;

        if (is_file_scope_line(stripped)) {
            g_string_append(file_scope, *p);
            g_string_append_c(file_scope, '\n');

            /* Check if this starts a multi-line block */
            depth = 0;
            count_braces(stripped, &depth);
            if (depth > 0)
                in_file_block = TRUE;
        } else {
            gsize slen = strlen(stripped);

            g_string_append(main_body, "    ");
            g_string_append(main_body, stripped);

            /*
             * Auto-append semicolon to C statements that need it.
             * Skip lines ending with ; { } , or \ (already terminated
             * or continuing).  Also skip C control flow lines like
             * if(...), for(...), while(...), else, do — these are
             * followed by a body statement, not a semicolon.
             */
            if (slen > 0) {
                char last = stripped[slen - 1];

                if (last != ';' && last != '{' && last != '}' &&
                    last != ',' && last != '\\' && last != ':')
                {
                    gboolean is_ctrl = FALSE;

                    if (strncmp(stripped, "if", 2) == 0 &&
                        (stripped[2] == ' ' || stripped[2] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "else", 4) == 0 &&
                             (stripped[4] == '\0' || stripped[4] == ' '))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "for", 3) == 0 &&
                             (stripped[3] == ' ' || stripped[3] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "while", 5) == 0 &&
                             (stripped[5] == ' ' || stripped[5] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "do", 2) == 0 &&
                             (stripped[2] == '\0' || stripped[2] == ' '))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "switch", 6) == 0 &&
                             (stripped[6] == ' ' || stripped[6] == '('))
                        is_ctrl = TRUE;

                    if (!is_ctrl)
                        g_string_append_c(main_body, ';');
                }
            }

            g_string_append_c(main_body, '\n');
        }
    }

    g_strfreev(lines);
}

/**
 * compile_c_region:
 * @code: accumulated C code (may contain file-scope and main-body items)
 *
 * Partitions the code into file-scope definitions and main-body
 * statements, generates a complete C source file, and compiles it.
 *
 * Returns: (transfer full) (nullable): path to the compiled binary
 */
static gchar *
compile_c_region(const gchar *code)
{
    GString *file_scope;
    GString *main_body;
    gchar *source;
    gchar *result;

    file_scope = g_string_new(NULL);
    main_body = g_string_new(NULL);

    partition_c_code(code, file_scope, main_body);

    source = g_strdup_printf(
        BACON_C_HEADERS
        "\n"
        "%s"
        "\n"
        "int main(int argc, char **argv) {\n"
        "    (void)argc; (void)argv;\n"
        "%s"
        "    return 0;\n"
        "}\n",
        file_scope->str, main_body->str);

    g_string_free(file_scope, TRUE);
    g_string_free(main_body, TRUE);

    result = compile_c_source(source);
    g_free(source);
    return result;
}

/* Forward declaration — looks_like_c is defined after this function */
static gboolean looks_like_c(const gchar *text);

/**
 * bacon_shell_generate_c_source:
 * @code: C source code (may contain file-scope and main-body items)
 *
 * Public wrapper for the partition+wrap logic.  Returns the complete
 * C source that bacon would compile, without actually compiling it.
 *
 * Returns: (transfer full): the generated C source.  Free with g_free().
 */
gchar *
bacon_shell_generate_c_source(const gchar *script)
{
    gchar **lines;
    gchar **p;
    GString *c_accum;
    GString *file_scope;
    GString *main_body;
    int brace_depth;
    gchar *source;

    g_return_val_if_fail(script != NULL, NULL);

    lines = g_strsplit(script, "\n", -1);
    c_accum = NULL;
    brace_depth = 0;
    file_scope = g_string_new(NULL);
    main_body = g_string_new(NULL);

    for (p = lines; *p != NULL; p++) {
        gchar *line;

        line = g_strstrip(*p);

        /* Inside braces — always accumulate as C */
        if (brace_depth > 0) {
            if (c_accum == NULL)
                c_accum = g_string_new(NULL);
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            count_braces(line, &brace_depth);
            continue;
        }

        /* C line continuation (prev line ended with , or () */
        if (c_accum != NULL && c_accum->len > 1) {
            gsize i = c_accum->len - 1;

            while (i > 0 && (c_accum->str[i] == '\n' ||
                             c_accum->str[i] == ' ' ||
                             c_accum->str[i] == '\t'))
                i--;
            if (c_accum->str[i] == ',' || c_accum->str[i] == '(' ||
                c_accum->str[i] == '\\')
            {
                g_string_append(c_accum, line);
                g_string_append_c(c_accum, '\n');
                count_braces(line, &brace_depth);
                continue;
            }
        }

        /* Blank lines */
        if (line[0] == '\0')
            continue;

        /* Comments vs preprocessor */
        if (line[0] == '#') {
            const gchar *after = line + 1;

            while (*after == ' ' || *after == '\t')
                after++;
            if (strncmp(after, "include", 7) == 0 ||
                strncmp(after, "define", 6) == 0 ||
                strncmp(after, "ifdef", 5) == 0 ||
                strncmp(after, "ifndef", 6) == 0 ||
                strncmp(after, "if", 2) == 0 ||
                strncmp(after, "else", 4) == 0 ||
                strncmp(after, "elif", 4) == 0 ||
                strncmp(after, "endif", 5) == 0 ||
                strncmp(after, "pragma", 6) == 0 ||
                strncmp(after, "undef", 5) == 0)
            {
                if (c_accum == NULL)
                    c_accum = g_string_new(NULL);
                g_string_append(c_accum, line);
                g_string_append_c(c_accum, '\n');
            }
            continue;
        }

        /* C expression with shell pipe: flush C, emit both parts */
        {
            gchar *c_expr = NULL;
            gchar *rest = NULL;

            if (is_c_expression(line, &c_expr, &rest)) {
                if (rest != NULL && rest[0] != '\0') {
                    /* Flush accumulated C first */
                    if (c_accum != NULL) {
                        partition_c_code(c_accum->str, file_scope,
                                         main_body);
                        g_string_free(c_accum, TRUE);
                        c_accum = NULL;
                        brace_depth = 0;
                    }
                    /* Emit C expression + shell pipe as comment */
                    g_string_append_printf(main_body,
                        "    %s; /* | %s */\n", c_expr, rest);
                    g_free(c_expr);
                    g_free(rest);
                    continue;
                }
                g_free(c_expr);
                g_free(rest);
            }
        }

        /* C line — accumulate */
        if (looks_like_c(line)) {
            if (c_accum == NULL)
                c_accum = g_string_new(NULL);
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            count_braces(line, &brace_depth);
            continue;
        }

        /* Shell line — flush C, emit system() call */
        if (c_accum != NULL) {
            partition_c_code(c_accum->str, file_scope, main_body);
            g_string_free(c_accum, TRUE);
            c_accum = NULL;
            brace_depth = 0;
        }

        /* Escape quotes in shell line for system() */
        {
            GString *escaped = g_string_new(NULL);
            const gchar *s;

            for (s = line; *s != '\0'; s++) {
                if (*s == '"' || *s == '\\')
                    g_string_append_c(escaped, '\\');
                g_string_append_c(escaped, *s);
            }
            g_string_append_printf(main_body,
                "    system(\"%s\");\n", escaped->str);
            g_string_free(escaped, TRUE);
        }
    }

    /* Flush remaining C */
    if (c_accum != NULL) {
        partition_c_code(c_accum->str, file_scope, main_body);
        g_string_free(c_accum, TRUE);
    }

    source = g_strdup_printf(
        BACON_C_HEADERS
        "\n"
        "%s"
        "\n"
        "int main(int argc, char **argv) {\n"
        "    (void)argc; (void)argv;\n"
        "%s"
        "    return 0;\n"
        "}\n",
        file_scope->str, main_body->str);

    g_string_free(file_scope, TRUE);
    g_string_free(main_body, TRUE);
    g_strfreev(lines);

    return source;
}

/**
 * looks_like_c:
 *
 * Quick check: returns %TRUE if a line looks like C code
 * (type declaration, function call, or block start).
 */
static gboolean
looks_like_c(const gchar *text)
{
    const gchar *p;
    const gchar *id_end;
    gchar *word;
    gboolean is_keyword;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Block start or end */
    if (*p == '{' || *p == '}')
        return TRUE;

    /* return statement */
    if (strncmp(p, "return ", 7) == 0 || strncmp(p, "return;", 7) == 0)
        return TRUE;

    /* C else keyword (else, else {, else if) */
    if (strncmp(p, "else", 4) == 0 &&
        (p[4] == '\0' || p[4] == ' ' || p[4] == '\t' || p[4] == '{'))
        return TRUE;

    /* C do keyword (do { ... } while) */
    if (strncmp(p, "do", 2) == 0 &&
        (p[2] == '\0' || p[2] == ' ' || p[2] == '\t' || p[2] == '{'))
        return TRUE;

    /* Type keyword → declaration */
    if (is_c_type_start(text))
        return TRUE;

    /* identifier-based checks */
    if (g_ascii_isalpha(*p) || *p == '_') {
        id_end = p;
        while (g_ascii_isalnum(*id_end) || *id_end == '_')
            id_end++;

        /* identifier( → C function call (exclude shell keywords) */
        if (*id_end == '(') {
            word = g_strndup(p, (gsize)(id_end - p));
            is_keyword = (g_strcmp0(word, "if") == 0 ||
                          g_strcmp0(word, "then") == 0 ||
                          g_strcmp0(word, "else") == 0 ||
                          g_strcmp0(word, "elif") == 0 ||
                          g_strcmp0(word, "fi") == 0 ||
                          g_strcmp0(word, "while") == 0 ||
                          g_strcmp0(word, "do") == 0 ||
                          g_strcmp0(word, "done") == 0 ||
                          g_strcmp0(word, "for") == 0 ||
                          g_strcmp0(word, "case") == 0 ||
                          g_strcmp0(word, "esac") == 0 ||
                          g_strcmp0(word, "until") == 0 ||
                          g_strcmp0(word, "function") == 0 ||
                          g_strcmp0(word, "test") == 0);
            g_free(word);
            if (!is_keyword)
                return TRUE;
        }

        /*
         * C control flow: for/while/if/switch followed by space then (
         * Shell uses different syntax (for x in, while cmd; do, if cmd; then)
         * so keyword + ( is reliably C.
         */
        {
            const gchar *after = id_end;

            while (*after == ' ' || *after == '\t')
                after++;
            if (*after == '(') {
                word = g_strndup(p, (gsize)(id_end - p));
                if (g_strcmp0(word, "for") == 0 ||
                    g_strcmp0(word, "while") == 0 ||
                    g_strcmp0(word, "if") == 0 ||
                    g_strcmp0(word, "switch") == 0 ||
                    g_strcmp0(word, "else") == 0)
                {
                    g_free(word);
                    return TRUE;
                }
                g_free(word);
            }
        }

        /*
         * User-defined type declaration: UpperCase [*]ident
         * Catches: Point p = ..., MyStruct *ptr, GValue val;
         * Requires first identifier to start uppercase to avoid
         * false positives with shell commands (echo, ls, etc.).
         */
        if (g_ascii_isupper(*p)) {
            const gchar *q = id_end;
            gboolean has_ptr = FALSE;

            while (*q == ' ' || *q == '\t')
                q++;

            /* Pointer stars */
            if (*q == '*') {
                has_ptr = TRUE;
                while (*q == '*' || *q == ' ' || *q == '\t')
                    q++;
            }

            /* Must be followed by another identifier */
            if (g_ascii_isalpha(*q) || *q == '_') {
                if (has_ptr)
                    return TRUE;  /* Type *var — pointer declaration */

                /* Type var — check for = [ ; , to confirm */
                {
                    const gchar *r = q;

                    while (g_ascii_isalnum(*r) || *r == '_')
                        r++;
                    while (*r == ' ' || *r == '\t')
                        r++;
                    if (*r == '=' || *r == '[' || *r == ';' ||
                        *r == ',' || *r == '{')
                        return TRUE;
                }
            }
        }

        /*
         * C assignment: ident = expr (space before =, unlike shell FOO=bar)
         * Also catches: ident += -= *= /= etc., ident++ ident--
         * And: ident[expr] = ..., ident.field = ..., ident->field = ...
         */
        {
            const gchar *q = id_end;

            /* Skip array subscript or member access */
            while (*q == '[' || *q == '.' ||
                   (*q == '-' && q[1] == '>')) {
                if (*q == '[') {
                    while (*q != '\0' && *q != ']') q++;
                    if (*q == ']') q++;
                } else if (*q == '-' && q[1] == '>') {
                    q += 2;
                    while (g_ascii_isalnum(*q) || *q == '_') q++;
                } else {
                    q++;
                    while (g_ascii_isalnum(*q) || *q == '_') q++;
                }
            }

            /* Need space before operator to distinguish from shell FOO=bar */
            if (*q == ' ' || *q == '\t') {
                while (*q == ' ' || *q == '\t')
                    q++;

                /* ident++ or ident-- (but NOT ident --flag) */
                if ((*q == '+' && q[1] == '+') ||
                    (*q == '-' && q[1] == '-'))
                {
                    const gchar *after = q + 2;
                    if (*after == '\0' || *after == ';' ||
                        *after == ' ' || *after == '\t' ||
                        *after == ')' || *after == ',')
                        return TRUE;
                }

                /* ident = expr  (space before =, not ==) */
                if (*q == '=' && q[1] != '=')
                    return TRUE;

                /* ident += -= *= /= %= etc. */
                if ((*q == '+' || *q == '-' || *q == '*' ||
                     *q == '/' || *q == '%' || *q == '&' ||
                     *q == '|' || *q == '^') && q[1] == '=')
                    return TRUE;
            }
        }
    }

    return FALSE;
}

/* ---- Control flow helpers ---- */

/**
 * find_keyword:
 * @text: text to search within
 * @keyword: keyword to find (e.g., "then", "fi", "do", "done")
 *
 * Finds a top-level keyword in @text, respecting quoting and nesting.
 * Returns pointer to the keyword, or %NULL if not found.
 */
static const gchar *
find_keyword(const gchar *text,
             const gchar *keyword)
{
    const gchar *p;
    gsize klen;

    klen = strlen(keyword);
    p = text;

    while (*p != '\0') {
        /* skip quoted strings */
        if (*p == '\'') {
            p++;
            while (*p != '\0' && *p != '\'') p++;
            if (*p == '\'') p++;
            continue;
        }
        if (*p == '"') {
            p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && *(p + 1) != '\0') p++;
                p++;
            }
            if (*p == '"') p++;
            continue;
        }

        /* Check for keyword at word boundary */
        if (strncmp(p, keyword, klen) == 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + klen) == '\0' || *(p + klen) == ' ' ||
                      *(p + klen) == '\t' || *(p + klen) == ';' ||
                      *(p + klen) == '\n');
            if (at_start && at_end)
                return p;
        }
        p++;
    }

    return NULL;
}

/**
 * find_matching_keyword:
 *
 * Finds the matching closing keyword for a compound command,
 * respecting nesting of the same construct.
 */
static const gchar *
find_matching_keyword(const gchar *text,
                      const gchar *open_kw,
                      const gchar *close_kw)
{
    const gchar *p;
    gint depth;
    gsize open_len;
    gsize close_len;

    p = text;
    depth = 1;
    open_len = strlen(open_kw);
    close_len = strlen(close_kw);

    while (*p != '\0' && depth > 0) {
        /* skip quotes */
        if (*p == '\'') {
            p++;
            while (*p != '\0' && *p != '\'') p++;
            if (*p == '\'') p++;
            continue;
        }
        if (*p == '"') {
            p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && *(p + 1) != '\0') p++;
                p++;
            }
            if (*p == '"') p++;
            continue;
        }

        /* Check for nested open keyword */
        if (strncmp(p, open_kw, open_len) == 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + open_len) == '\0' || *(p + open_len) == ' ' ||
                      *(p + open_len) == '\t' || *(p + open_len) == ';' ||
                      *(p + open_len) == '\n');
            if (at_start && at_end)
                depth++;
        }

        /* Check for close keyword */
        if (strncmp(p, close_kw, close_len) == 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + close_len) == '\0' || *(p + close_len) == ' ' ||
                      *(p + close_len) == '\t' || *(p + close_len) == ';' ||
                      *(p + close_len) == '\n');
            if (at_start && at_end) {
                depth--;
                if (depth == 0)
                    return p;
            }
        }
        p++;
    }

    return NULL;
}

/**
 * extract_between:
 *
 * Extracts and trims text between two pointers.
 */
static gchar *
extract_between(const gchar *start,
                const gchar *end)
{
    gchar *s;

    if (end <= start)
        return g_strdup("");
    s = g_strndup(start, (gsize)(end - start));
    return g_strstrip(s);
}

/**
 * skip_semicolons:
 *
 * Skips leading semicolons and whitespace.
 */
static const gchar *
skip_semicolons(const gchar *p)
{
    while (*p == ';' || *p == ' ' || *p == '\t' || *p == '\n')
        p++;
    return p;
}

/**
 * find_keyword_skip_nested_if:
 * @text: text to search within
 * @keyword: keyword to find (e.g., "elif", "else")
 * @boundary: do not search past this pointer (usually fi_kw)
 *
 * Like find_keyword() but skips over nested if...fi blocks so that
 * an inner elif/else is not matched as belonging to the outer if.
 */
static const gchar *
find_keyword_skip_nested_if(const gchar *text,
                            const gchar *keyword,
                            const gchar *boundary)
{
    const gchar *p;
    gsize klen;
    gint if_depth;

    klen = strlen(keyword);
    p = text;
    if_depth = 0;

    while (*p != '\0' && p < boundary) {
        /* skip quoted strings */
        if (*p == '\'') {
            p++;
            while (*p != '\0' && *p != '\'') p++;
            if (*p == '\'') p++;
            continue;
        }
        if (*p == '"') {
            p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && *(p + 1) != '\0') p++;
                p++;
            }
            if (*p == '"') p++;
            continue;
        }

        /* Track nested if...fi depth */
        if (strncmp(p, "if", 2) == 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + 2) == ' ' || *(p + 2) == '\t' ||
                      *(p + 2) == ';' || *(p + 2) == '\n');
            if (at_start && at_end)
                if_depth++;
        }
        if (strncmp(p, "fi", 2) == 0 && if_depth > 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + 2) == '\0' || *(p + 2) == ' ' ||
                      *(p + 2) == '\t' || *(p + 2) == ';' ||
                      *(p + 2) == '\n');
            if (at_start && at_end) {
                if_depth--;
                p += 2;
                continue;
            }
        }

        /* Only match keyword at top level (no nesting) */
        if (if_depth == 0 && strncmp(p, keyword, klen) == 0) {
            gboolean at_start;
            gboolean at_end;

            at_start = (p == text || *(p - 1) == ' ' || *(p - 1) == '\t' ||
                        *(p - 1) == ';' || *(p - 1) == '\n');
            at_end = (*(p + klen) == '\0' || *(p + klen) == ' ' ||
                      *(p + klen) == '\t' || *(p + klen) == ';' ||
                      *(p + klen) == '\n');
            if (at_start && at_end)
                return p;
        }
        p++;
    }

    return NULL;
}

/**
 * try_if_command:
 *
 * Handles:  if COND; then BODY; [elif COND; then BODY;]... [else BODY;] fi
 * Returns TRUE if the text was an if command.
 */
static gboolean
try_if_command(BaconShell  *self,
               const gchar *text,
               gint        *exit_code)
{
    const gchar *if_kw;
    const gchar *fi_kw;
    const gchar *then_kw;
    const gchar *else_kw;
    const gchar *elif_kw;
    const gchar *cond_start;
    gchar *cond;
    gint ret;

    /* Must start with "if" */
    if_kw = text;
    while (*if_kw == ' ' || *if_kw == '\t') if_kw++;
    if (strncmp(if_kw, "if", 2) != 0)
        return FALSE;
    if (*(if_kw + 2) != ' ' && *(if_kw + 2) != '\t')
        return FALSE;

    fi_kw = find_matching_keyword(if_kw + 2, "if", "fi");
    if (fi_kw == NULL)
        return FALSE;

    cond_start = if_kw + 3;

    while (TRUE) {
        /* Find "then" */
        then_kw = find_keyword(cond_start, "then");
        if (then_kw == NULL || then_kw > fi_kw)
            break;

        cond = extract_between(cond_start, then_kw);

        /* Execute condition */
        ret = bacon_shell_execute_line(self, cond);
        g_free(cond);

        if (ret == 0) {
            /* Condition true — find the body end (elif, else, or fi) */
            const gchar *body_start;
            const gchar *body_end;
            gchar *body;

            body_start = skip_semicolons(then_kw + 4);
            elif_kw = find_keyword_skip_nested_if(body_start, "elif",
                                                   fi_kw);
            else_kw = find_keyword_skip_nested_if(body_start, "else",
                                                   fi_kw);

            body_end = fi_kw;
            if (elif_kw != NULL && elif_kw < body_end)
                body_end = elif_kw;
            if (else_kw != NULL && else_kw < body_end)
                body_end = else_kw;

            body = extract_between(body_start, body_end);
            *exit_code = bacon_shell_execute_line(self, body);
            g_free(body);
            return TRUE;
        }

        /* Condition false — look for elif or else */
        {
            const gchar *after_then;

            after_then = skip_semicolons(then_kw + 4);

            elif_kw = find_keyword_skip_nested_if(after_then, "elif",
                                                   fi_kw);
            else_kw = find_keyword_skip_nested_if(after_then, "else",
                                                   fi_kw);

            /* Skip the body to find elif/else */
            if (elif_kw != NULL && elif_kw < fi_kw &&
                (else_kw == NULL || elif_kw < else_kw)) {
                /* elif — continue the loop with new condition */
                cond_start = skip_semicolons(elif_kw + 4);
                continue;
            }

            if (else_kw != NULL && else_kw < fi_kw) {
                /* else — execute the else body */
                gchar *body;

                body = extract_between(skip_semicolons(else_kw + 4), fi_kw);
                *exit_code = bacon_shell_execute_line(self, body);
                g_free(body);
                return TRUE;
            }

            /* No elif/else — condition was false, nothing to do */
            *exit_code = 0;
            return TRUE;
        }
    }

    *exit_code = 0;
    return TRUE;
}

/**
 * try_for_command:
 *
 * Handles:  for VAR in WORD...; do BODY; done
 * Returns TRUE if the text was a for command.
 */
static gboolean
try_for_command(BaconShell  *self,
                const gchar *text,
                gint        *exit_code)
{
    BaconShellPrivate *priv;
    const gchar *for_kw;
    const gchar *in_kw;
    const gchar *do_kw;
    const gchar *done_kw;
    g_autofree gchar *var_name = NULL;
    g_autofree gchar *list_str = NULL;
    g_autofree gchar *body = NULL;
    gchar **words;
    gint i;

    for_kw = text;
    while (*for_kw == ' ' || *for_kw == '\t') for_kw++;
    if (strncmp(for_kw, "for", 3) != 0)
        return FALSE;
    if (*(for_kw + 3) != ' ' && *(for_kw + 3) != '\t')
        return FALSE;

    done_kw = find_matching_keyword(for_kw + 3, "for", "done");
    if (done_kw == NULL)
        return FALSE;

    /* Arithmetic for: for ((init; cond; step)); do body; done */
    {
        const gchar *after_for;

        after_for = for_kw + 3;
        while (*after_for == ' ' || *after_for == '\t') after_for++;

        if (after_for[0] == '(' && after_for[1] == '(') {
            const gchar *close_paren;
            gchar *init_str;
            gchar *cond_str;
            gchar *step_str;
            gchar *body_arith;
            const gchar *s1;
            const gchar *s2;
            const gchar *arith_do;

            close_paren = strstr(after_for + 2, "))");
            if (close_paren == NULL)
                return FALSE;

            /* Split init;cond;step */
            s1 = strchr(after_for + 2, ';');
            if (s1 == NULL || s1 > close_paren)
                return FALSE;
            s2 = strchr(s1 + 1, ';');
            if (s2 == NULL || s2 > close_paren)
                return FALSE;

            init_str = g_strndup(after_for + 2,
                                  (gsize)(s1 - after_for - 2));
            cond_str = g_strndup(s1 + 1, (gsize)(s2 - s1 - 1));
            step_str = g_strndup(s2 + 1, (gsize)(close_paren - s2 - 1));

            arith_do = find_keyword(close_paren + 2, "do");
            if (arith_do == NULL) {
                g_free(init_str);
                g_free(cond_str);
                g_free(step_str);
                return FALSE;
            }
            body_arith = extract_between(
                skip_semicolons(arith_do + 2), done_kw);

            priv = bacon_shell_get_instance_private(self);
            *exit_code = 0;

            /* Execute init */
            bacon_parser_eval_arithmetic(priv->parser, init_str,
                                          priv->env);

            /* Loop: check cond, execute body, execute step */
            for (;;) {
                long long cond_val;

                cond_val = bacon_parser_eval_arithmetic(
                    priv->parser, cond_str, priv->env);
                if (cond_val == 0)
                    break;

                *exit_code = bacon_shell_execute_line(self, body_arith);

                if (bacon_return_is_requested())
                    break;
                if (bacon_break_get_level() > 0) {
                    bacon_break_decrement();
                    break;
                }
                if (bacon_continue_get_level() > 0)
                    bacon_continue_decrement();

                bacon_parser_eval_arithmetic(priv->parser, step_str,
                                              priv->env);
            }

            g_free(init_str);
            g_free(cond_str);
            g_free(step_str);
            g_free(body_arith);
            return TRUE;
        }
    }

    in_kw = find_keyword(for_kw + 4, "in");
    do_kw = find_keyword(for_kw + 4, "do");
    if (in_kw == NULL || do_kw == NULL)
        return FALSE;
    if (in_kw > do_kw || do_kw > done_kw)
        return FALSE;

    priv = bacon_shell_get_instance_private(self);

    var_name = extract_between(for_kw + 4, in_kw);
    list_str = extract_between(in_kw + 2, do_kw);
    body = extract_between(skip_semicolons(do_kw + 2), done_kw);

    /*
     * The text between `in` and `do` includes the `;` that separates the
     * word list from the `do` keyword, e.g. `for x in a b; do` yields
     * "a b;" and `for x in ; do` yields ";".  g_strsplit_set() only
     * breaks on whitespace, so without trimming the trailing ";" clings
     * to the last word and a bare ";" list runs one spurious iteration
     * with the loop variable set to ";".  Strip leading/trailing
     * whitespace and semicolons so an empty list produces no iterations
     * and the separator ";" never becomes a word.
     */
    {
        gsize llen;
        gsize rlen;
        gchar *trimmed;

        llen = 0;
        rlen = strlen(list_str);
        while (llen < rlen &&
               (list_str[llen] == ' ' || list_str[llen] == '\t' ||
                list_str[llen] == '\n' || list_str[llen] == ';'))
            llen++;
        while (rlen > llen &&
               (list_str[rlen - 1] == ' ' || list_str[rlen - 1] == '\t' ||
                list_str[rlen - 1] == '\n' || list_str[rlen - 1] == ';'))
            rlen--;
        trimmed = g_strndup(list_str + llen, rlen - llen);
        g_free(list_str);
        list_str = trimmed;
    }

    /*
     * Expand the list before splitting it.
     *
     * Compound commands are detected before the expansion pipeline runs,
     * so this text arrives raw: `for f in *.c` iterated the literal
     * string "*.c", and `for x in $(cmd)` was split on whitespace into
     * "$(cmd)" fragments -- "$(echo", "a", "b)" -- rather than being
     * substituted first.  Expand variables, command substitution and
     * arithmetic here, then split, then glob each resulting word the way
     * an ordinary command line would be.
     */
    {
        BaconShellPrivate *lpriv;
        gchar *expanded_list;

        lpriv = bacon_shell_get_instance_private(self);
        expanded_list = bacon_parser_expand_variables(lpriv->parser,
                                                       list_str, lpriv->env);
        if (expanded_list != NULL) {
            g_free(list_str);
            list_str = expanded_list;
        }
    }

    {
        gchar **raw_words;
        GPtrArray *globbed;
        guint wi;

        raw_words = g_strsplit_set(list_str, " \t\n", -1);
        globbed = g_ptr_array_new();

        for (wi = 0; raw_words[wi] != NULL; wi++) {
            const gchar *rw;

            rw = raw_words[wi];
            if (rw[0] == '\0') {
                continue;
            }

            /* Only unquoted words containing a metacharacter glob. */
            if (rw[0] != '"' && rw[0] != '\'' &&
                (strchr(rw, '*') != NULL || strchr(rw, '?') != NULL ||
                 strchr(rw, '[') != NULL)) {
                GPtrArray *matches;
                guint mi;

                matches = bacon_glob_expand(rw);
                for (mi = 0; mi < matches->len; mi++)
                    g_ptr_array_add(globbed,
                        g_strdup(g_ptr_array_index(matches, mi)));
                g_ptr_array_unref(matches);
            } else {
                g_ptr_array_add(globbed, g_strdup(rw));
            }
        }

        g_strfreev(raw_words);
        g_ptr_array_add(globbed, NULL);
        words = (gchar **)g_ptr_array_free(globbed, FALSE);
    }

    *exit_code = 0;

    for (i = 0; words[i] != NULL; i++) {
        gchar *word;
        gchar *clean;

        word = words[i];

        /* Skip empty words and any stray ";" separators that ended up
         * between list items (e.g. `for x in a ; b; do`). */
        if (word[0] == '\0' || g_strcmp0(word, ";") == 0)
            continue;

        /* Strip one layer of surrounding single or double quotes so a
         * quoted item like "a;b" is iterated as a;b, not "a;b". */
        clean = word;
        if (clean[0] == '"' && clean[1] != '\0' &&
            clean[strlen(clean) - 1] == '"')
        {
            clean = g_strndup(clean + 1, strlen(clean) - 2);
        } else if (clean[0] == '\'' && clean[1] != '\0' &&
                   clean[strlen(clean) - 1] == '\'')
        {
            clean = g_strndup(clean + 1, strlen(clean) - 2);
        }

        bacon_environment_set(priv->env, var_name, clean);
        if (clean != word)
            g_free(clean);

        *exit_code = bacon_shell_execute_line(self, body);

        /* Check for break/continue/return */
        if (bacon_return_is_requested())
            break;
        if (bacon_break_get_level() > 0) {
            bacon_break_decrement();
            break;
        }
        if (bacon_continue_get_level() > 0) {
            bacon_continue_decrement();
            /* continue to next iteration */
        }
    }

    g_strfreev(words);
    return TRUE;
}

/**
 * try_while_command:
 *
 * Handles:  while COND; do BODY; done
 *           until COND; do BODY; done
 * Returns TRUE if the text was a while/until command.
 */
static gboolean
try_while_command(BaconShell  *self,
                  const gchar *text,
                  gint        *exit_code)
{
    const gchar *kw;
    const gchar *do_kw;
    const gchar *done_kw;
    gchar *cond;
    gchar *body;
    gboolean is_until;

    kw = text;
    while (*kw == ' ' || *kw == '\t') kw++;

    if (strncmp(kw, "while", 5) == 0 &&
        (*(kw + 5) == ' ' || *(kw + 5) == '\t')) {
        is_until = FALSE;
    } else if (strncmp(kw, "until", 5) == 0 &&
               (*(kw + 5) == ' ' || *(kw + 5) == '\t')) {
        is_until = TRUE;
    } else {
        return FALSE;
    }

    done_kw = find_matching_keyword(kw + 5, is_until ? "until" : "while",
                                     "done");
    if (done_kw == NULL)
        return FALSE;

    do_kw = find_keyword(kw + 6, "do");
    if (do_kw == NULL || do_kw > done_kw)
        return FALSE;

    cond = extract_between(kw + 6, do_kw);
    body = extract_between(skip_semicolons(do_kw + 2), done_kw);

    *exit_code = 0;
    while (TRUE) {
        gint ret;

        ret = bacon_shell_execute_line(self, cond);
        if (is_until ? (ret == 0) : (ret != 0))
            break;
        *exit_code = bacon_shell_execute_line(self, body);

        /* Check for break/continue/return */
        if (bacon_return_is_requested())
            break;
        if (bacon_break_get_level() > 0) {
            bacon_break_decrement();
            break;
        }
        if (bacon_continue_get_level() > 0) {
            bacon_continue_decrement();
            /* continue to next iteration */
        }
    }

    g_free(cond);
    g_free(body);
    return TRUE;
}

/**
 * try_case_command:
 *
 * Handles:  case WORD in PATTERN) BODY;; ... esac
 * Returns TRUE if the text was a case command.
 */
static gboolean
try_case_command(BaconShell  *self,
                 const gchar *text,
                 gint        *exit_code)
{
    const gchar *case_kw;
    const gchar *in_kw;
    const gchar *esac_kw;
    gchar *word;
    const gchar *p;

    case_kw = text;
    while (*case_kw == ' ' || *case_kw == '\t') case_kw++;
    if (strncmp(case_kw, "case", 4) != 0)
        return FALSE;
    if (*(case_kw + 4) != ' ' && *(case_kw + 4) != '\t')
        return FALSE;

    esac_kw = find_keyword(case_kw + 5, "esac");
    if (esac_kw == NULL)
        return FALSE;

    in_kw = find_keyword(case_kw + 5, "in");
    if (in_kw == NULL || in_kw > esac_kw)
        return FALSE;

    word = extract_between(case_kw + 5, in_kw);

    /*
     * Expand the subject.
     *
     * Compound commands are detected *before* variable expansion (so a
     * loop body keeps $i literal until each iteration), which means the
     * word arrives here unexpanded: `case $V in ...` compared the
     * literal string "$V" against every pattern and therefore matched
     * nothing at all -- not even the *) default, since that is reached
     * by falling through the earlier arms rather than by comparison.
     */
    {
        BaconShellPrivate *wpriv;
        gchar *expanded_word;

        wpriv = bacon_shell_get_instance_private(self);
        expanded_word = bacon_parser_expand_variables(wpriv->parser, word,
                                                      wpriv->env);
        if (expanded_word != NULL) {
            g_free(word);
            word = g_strstrip(expanded_word);
        }

        /* `case "$V" in a*)` must compare abc, not "abc". */
        {
            gsize wlen;

            wlen = strlen(word);
            if (wlen >= 2 &&
                ((word[0] == '"' && word[wlen - 1] == '"') ||
                 (word[0] == '\'' && word[wlen - 1] == '\''))) {
                gchar *unquoted;

                unquoted = g_strndup(word + 1, wlen - 2);
                g_free(word);
                word = unquoted;
            }
        }
    }

    p = skip_semicolons(in_kw + 2);

    *exit_code = 0;

    {
        gboolean fallthrough;

        fallthrough = FALSE;

        while (p < esac_kw) {
            const gchar *paren;
            const gchar *term;
            gchar *pattern;
            gchar *body;
            gboolean matched;
            gint term_type; /* 0 = ;;  1 = ;&  2 = ;;&  3 = esac */

            /* Skip whitespace/semicolons */
            while (p < esac_kw && (*p == ' ' || *p == '\t' || *p == ';' ||
                   *p == '\n'))
                p++;
            if (p >= esac_kw)
                break;

            /* Find pattern) */
            paren = strchr(p, ')');
            if (paren == NULL || paren >= esac_kw)
                break;

            pattern = extract_between(p, paren);

            /* Find terminator: ;;&, ;&, ;;, or esac */
            {
                const gchar *scan;

                term = NULL;
                term_type = 3; /* default: esac */
                for (scan = paren + 1; scan < esac_kw; scan++) {
                    if (*scan == '\'' || *scan == '"') {
                        gchar q;

                        q = *scan;
                        scan++;
                        while (scan < esac_kw && *scan != q) {
                            if (*scan == '\\' && q == '"')
                                scan++;
                            scan++;
                        }
                        continue;
                    }
                    if (*scan == ';' && (scan + 1) < esac_kw) {
                        if (*(scan + 1) == ';' && (scan + 2) < esac_kw &&
                            *(scan + 2) == '&')
                        {
                            term = scan;
                            term_type = 2; /* ;;& */
                            break;
                        }
                        if (*(scan + 1) == ';') {
                            term = scan;
                            term_type = 0; /* ;; */
                            break;
                        }
                        if (*(scan + 1) == '&') {
                            term = scan;
                            term_type = 1; /* ;& */
                            break;
                        }
                    }
                }
            }

            if (term != NULL) {
                body = extract_between(paren + 1, term);
                if (term_type == 2)
                    p = term + 3; /* skip ;;& */
                else if (term_type == 0)
                    p = term + 2; /* skip ;; */
                else
                    p = term + 2; /* skip ;& */
            } else {
                body = extract_between(paren + 1, esac_kw);
                p = esac_kw;
            }

            /* Match: * matches everything, glob match otherwise */
            matched = fallthrough; /* ;& carries forward */
            if (!matched) {
                if (g_strcmp0(pattern, "*") == 0) {
                    matched = TRUE;
                } else {
                    gchar **pats;
                    gint j;

                    pats = g_strsplit(pattern, "|", -1);
                    for (j = 0; pats[j] != NULL; j++) {
                        gchar *pat;

                        pat = g_strstrip(g_strdup(pats[j]));
                        if (g_pattern_match_simple(pat, word))
                            matched = TRUE;
                        g_free(pat);
                        if (matched)
                            break;
                    }
                    g_strfreev(pats);
                }
            }
            fallthrough = FALSE;

            if (matched) {
                *exit_code = bacon_shell_execute_line(self, body);
                g_free(pattern);
                g_free(body);
                if (term_type == 1) {
                    /* ;& — fallthrough: execute next body unconditionally */
                    fallthrough = TRUE;
                    continue;
                } else if (term_type == 2) {
                    /* ;;& — test next pattern */
                    continue;
                }
                break; /* ;; — stop */
            }

            g_free(pattern);
            g_free(body);
        }
    }

    g_free(word);
    return TRUE;
}

/**
 * try_function_def:
 *
 * Handles:  name() { BODY; }
 * Returns TRUE if the text was a function definition.
 */
static gboolean
try_function_def(BaconShell  *self,
                 const gchar *text,
                 gint        *exit_code)
{
    BaconShellPrivate *priv;
    const gchar *p;
    const gchar *name_start;
    const gchar *name_end;
    const gchar *brace_open;
    const gchar *brace_close;
    gchar *func_name;
    gchar *func_body;

    {
        gboolean has_keyword;

        p = text;
        while (*p == ' ' || *p == '\t') p++;

        /* Support "function name { }" syntax (without parens) */
        has_keyword = FALSE;
        if (g_str_has_prefix(p, "function") &&
            (p[8] == ' ' || p[8] == '\t'))
        {
            has_keyword = TRUE;
            p += 8;
            while (*p == ' ' || *p == '\t') p++;
        }

        name_start = p;

        /* Skip the function name (alphanumeric + underscore) */
        while (*p != '\0' && (g_ascii_isalnum(*p) || *p == '_'))
            p++;
        name_end = p;

        if (name_end == name_start)
            return FALSE;

        /* Skip whitespace */
        while (*p == ' ' || *p == '\t') p++;

        /* With "function" keyword, () is optional.
         * Without keyword, () is required. */
        if (*p == '(' && *(p + 1) == ')') {
            p += 2;
        } else if (!has_keyword) {
            return FALSE;
        }

        /* Skip whitespace */
        while (*p == ' ' || *p == '\t') p++;
    }

    /* Skip whitespace */
    while (*p == ' ' || *p == '\t') p++;

    /* Must have { */
    if (*p != '{')
        return FALSE;
    brace_open = p;

    /* Find matching } */
    {
        gint depth;

        depth = 1;
        p++;
        while (*p != '\0' && depth > 0) {
            if (*p == '\'') {
                p++;
                while (*p != '\0' && *p != '\'') p++;
                if (*p == '\'') p++;
                continue;
            }
            if (*p == '"') {
                p++;
                while (*p != '\0' && *p != '"') {
                    if (*p == '\\' && *(p + 1) != '\0') p++;
                    p++;
                }
                if (*p == '"') p++;
                continue;
            }
            if (*p == '{') depth++;
            else if (*p == '}') depth--;
            if (depth > 0) p++;
        }
        if (depth != 0)
            return FALSE;
        brace_close = p;
    }

    priv = bacon_shell_get_instance_private(self);
    func_name = g_strndup(name_start, (gsize)(name_end - name_start));
    func_body = extract_between(brace_open + 1, brace_close);

    g_hash_table_replace(priv->shell_funcs, func_name, func_body);
    *exit_code = 0;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* [[ ]] extended test — recursive descent evaluator                    */
/* ------------------------------------------------------------------ */

/*
 * Token type for the [[ ]] tokeniser.  We split on whitespace but
 * keep quoted strings (single or double) as single tokens with the
 * quotes stripped.
 */
typedef struct {
	gchar **tokens;
	gint    count;
	gint    pos;
} DblBracketCtx;

static const gchar *
dbl_peek(DblBracketCtx *ctx)
{
	if (ctx->pos >= ctx->count)
		return NULL;
	return ctx->tokens[ctx->pos];
}

static const gchar *
dbl_advance(DblBracketCtx *ctx)
{
	if (ctx->pos >= ctx->count)
		return NULL;
	return ctx->tokens[ctx->pos++];
}

/* Forward declarations for the recursive-descent evaluator */
static gboolean dbl_eval_or(DblBracketCtx *ctx, BaconEnvironment *env);
static gboolean dbl_eval_and(DblBracketCtx *ctx, BaconEnvironment *env);
static gboolean dbl_eval_not(DblBracketCtx *ctx, BaconEnvironment *env);
static gboolean dbl_eval_primary(DblBracketCtx *ctx, BaconEnvironment *env);

/*
 * dbl_test_file:
 *
 * Evaluate a unary file test operator.
 */
static gboolean
dbl_test_file(const gchar *op,
              const gchar *path)
{
	struct stat st;

	if (g_strcmp0(op, "-e") == 0)
		return (stat(path, &st) == 0);
	if (g_strcmp0(op, "-f") == 0)
		return (stat(path, &st) == 0 && S_ISREG(st.st_mode));
	if (g_strcmp0(op, "-d") == 0)
		return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
	if (g_strcmp0(op, "-r") == 0)
		return (access(path, R_OK) == 0);
	if (g_strcmp0(op, "-w") == 0)
		return (access(path, W_OK) == 0);
	if (g_strcmp0(op, "-x") == 0)
		return (access(path, X_OK) == 0);
	if (g_strcmp0(op, "-s") == 0)
		return (stat(path, &st) == 0 && st.st_size > 0);
	if (g_strcmp0(op, "-L") == 0 || g_strcmp0(op, "-h") == 0)
		return (lstat(path, &st) == 0 && S_ISLNK(st.st_mode));
	if (g_strcmp0(op, "-p") == 0)
		return (stat(path, &st) == 0 && S_ISFIFO(st.st_mode));
	if (g_strcmp0(op, "-S") == 0)
		return (stat(path, &st) == 0 && S_ISSOCK(st.st_mode));
	if (g_strcmp0(op, "-b") == 0)
		return (stat(path, &st) == 0 && S_ISBLK(st.st_mode));
	if (g_strcmp0(op, "-c") == 0)
		return (stat(path, &st) == 0 && S_ISCHR(st.st_mode));

	return FALSE;
}

/*
 * dbl_eval_primary:
 *
 * Evaluate a primary expression inside [[ ]].
 * Handles parenthesised groups, unary operators, binary operators,
 * and bare strings.
 */
static gboolean
dbl_eval_primary(DblBracketCtx *ctx,
                 BaconEnvironment *env)
{
	const gchar *tok;
	const gchar *next;

	tok = dbl_advance(ctx);
	if (tok == NULL)
		return FALSE;

	/* parenthesised group */
	if (g_strcmp0(tok, "(") == 0) {
		gboolean result;

		result = dbl_eval_or(ctx, env);
		if (dbl_peek(ctx) != NULL && g_strcmp0(dbl_peek(ctx), ")") == 0)
			dbl_advance(ctx);
		return result;
	}

	/* unary negation — handled by dbl_eval_not, but tolerate it here too */
	if (g_strcmp0(tok, "!") == 0)
		return !dbl_eval_primary(ctx, env);

	/* unary string tests: -n STRING, -z STRING */
	if (g_strcmp0(tok, "-n") == 0) {
		const gchar *s;

		s = dbl_advance(ctx);
		return (s != NULL && s[0] != '\0');
	}
	if (g_strcmp0(tok, "-z") == 0) {
		const gchar *s;

		s = dbl_advance(ctx);
		return (s == NULL || s[0] == '\0');
	}

	/* unary file tests */
	if (tok[0] == '-' && tok[1] != '\0' && tok[2] == '\0') {
		gchar flag = tok[1];

		if (flag == 'f' || flag == 'd' || flag == 'e' ||
		    flag == 'r' || flag == 'w' || flag == 'x' ||
		    flag == 's' || flag == 'L' || flag == 'h' ||
		    flag == 'p' || flag == 'S' || flag == 'b' ||
		    flag == 'c')
		{
			const gchar *path;

			path = dbl_advance(ctx);
			if (path == NULL)
				return FALSE;
			return dbl_test_file(tok, path);
		}
	}

	/* binary operators — peek at the next token */
	next = dbl_peek(ctx);
	if (next != NULL) {
		/* =~ regex match */
		if (g_strcmp0(next, "=~") == 0) {
			GString *pat_buf;
			gchar *pat_str;
			GRegex *regex;
			GMatchInfo *match_info;
			GError *err = NULL;
			gboolean result;
			gint i;

			dbl_advance(ctx);  /* consume =~ */

			/*
			 * The regex pattern may span multiple tokens
			 * because ( and ) are split by the tokeniser.
			 * Reassemble everything until && || or end.
			 */
			pat_buf = g_string_new(NULL);
			while (ctx->pos < ctx->count) {
				const gchar *t;

				t = ctx->tokens[ctx->pos];
				if (g_strcmp0(t, "&&") == 0 ||
				    g_strcmp0(t, "||") == 0)
					break;
				g_string_append(pat_buf, t);
				ctx->pos++;
			}

			pat_str = g_string_free(pat_buf, FALSE);
			if (pat_str[0] == '\0') {
				g_free(pat_str);
				return FALSE;
			}

			regex = g_regex_new(pat_str, 0, 0, &err);
			if (regex == NULL) {
				g_clear_error(&err);
				g_free(pat_str);
				return FALSE;
			}

			result = g_regex_match(regex, tok, 0, &match_info);

			/* Store capture groups in BASH_REMATCH_N env vars */
			if (result && env != NULL) {
				gint match_count;

				match_count = g_match_info_get_match_count(match_info);
				for (i = 0; i < match_count; i++) {
					gchar *captured;
					gchar var_name[32];

					captured = g_match_info_fetch(match_info, i);
					g_snprintf(var_name, sizeof(var_name),
					           "BASH_REMATCH_%d", i);
					bacon_environment_set(env, var_name,
					                      captured ? captured : "");
					g_free(captured);
				}
			}

			g_match_info_free(match_info);
			g_regex_unref(regex);
			g_free(pat_str);
			return result;
		}

		/* == and != with glob pattern matching */
		if (g_strcmp0(next, "==") == 0) {
			const gchar *rhs;

			dbl_advance(ctx);
			rhs = dbl_advance(ctx);
			if (rhs == NULL)
				return FALSE;
			return g_pattern_match_simple(rhs, tok);
		}
		if (g_strcmp0(next, "!=") == 0) {
			const gchar *rhs;

			dbl_advance(ctx);
			rhs = dbl_advance(ctx);
			if (rhs == NULL)
				return TRUE;
			return !g_pattern_match_simple(rhs, tok);
		}

		/* < > lexicographic string comparison */
		if (g_strcmp0(next, "<") == 0) {
			const gchar *rhs;

			dbl_advance(ctx);
			rhs = dbl_advance(ctx);
			if (rhs == NULL)
				return FALSE;
			return (g_strcmp0(tok, rhs) < 0);
		}
		if (g_strcmp0(next, ">") == 0) {
			const gchar *rhs;

			dbl_advance(ctx);
			rhs = dbl_advance(ctx);
			if (rhs == NULL)
				return FALSE;
			return (g_strcmp0(tok, rhs) > 0);
		}

		/* integer comparisons */
		if (g_strcmp0(next, "-eq") == 0 || g_strcmp0(next, "-ne") == 0 ||
		    g_strcmp0(next, "-lt") == 0 || g_strcmp0(next, "-gt") == 0 ||
		    g_strcmp0(next, "-le") == 0 || g_strcmp0(next, "-ge") == 0)
		{
			const gchar *rhs;
			glong a;
			glong b;

			dbl_advance(ctx);
			rhs = dbl_advance(ctx);
			if (rhs == NULL)
				return FALSE;

			a = strtol(tok, NULL, 10);
			b = strtol(rhs, NULL, 10);

			if (g_strcmp0(next, "-eq") == 0) return (a == b);
			if (g_strcmp0(next, "-ne") == 0) return (a != b);
			if (g_strcmp0(next, "-lt") == 0) return (a < b);
			if (g_strcmp0(next, "-gt") == 0) return (a > b);
			if (g_strcmp0(next, "-le") == 0) return (a <= b);
			if (g_strcmp0(next, "-ge") == 0) return (a >= b);
		}
	}

	/* bare string — true if non-empty */
	return (tok[0] != '\0');
}

/*
 * dbl_eval_not:
 *
 * Handle ! negation prefix.
 */
static gboolean
dbl_eval_not(DblBracketCtx *ctx,
             BaconEnvironment *env)
{
	if (dbl_peek(ctx) != NULL && g_strcmp0(dbl_peek(ctx), "!") == 0) {
		dbl_advance(ctx);
		return !dbl_eval_not(ctx, env);
	}
	return dbl_eval_primary(ctx, env);
}

/*
 * dbl_eval_and:
 *
 * Handle && logical AND (left-associative, short-circuit).
 */
static gboolean
dbl_eval_and(DblBracketCtx *ctx,
             BaconEnvironment *env)
{
	gboolean result;

	result = dbl_eval_not(ctx, env);

	while (dbl_peek(ctx) != NULL && g_strcmp0(dbl_peek(ctx), "&&") == 0) {
		dbl_advance(ctx);
		if (!result) {
			/* short-circuit: still parse RHS but discard */
			(void)dbl_eval_not(ctx, env);
		} else {
			result = dbl_eval_not(ctx, env);
		}
	}

	return result;
}

/*
 * dbl_eval_or:
 *
 * Handle || logical OR (left-associative, short-circuit).
 */
static gboolean
dbl_eval_or(DblBracketCtx *ctx,
            BaconEnvironment *env)
{
	gboolean result;

	result = dbl_eval_and(ctx, env);

	while (dbl_peek(ctx) != NULL && g_strcmp0(dbl_peek(ctx), "||") == 0) {
		dbl_advance(ctx);
		if (result) {
			/* short-circuit: still parse RHS but discard */
			(void)dbl_eval_and(ctx, env);
		} else {
			result = dbl_eval_and(ctx, env);
		}
	}

	return result;
}

/*
 * dbl_bracket_tokenise:
 *
 * Splits the content between [[ and ]] into tokens.  Whitespace
 * separates tokens.  Quoted strings (single or double) are kept as
 * one token with quotes stripped.  Special two-character operators
 * (&&, ||, ==, !=, =~) are split from adjacent text.
 *
 * Returns a NULL-terminated array of tokens.  Free with g_strfreev().
 * Sets *out_count to the number of tokens.
 */
static gchar **
dbl_bracket_tokenise(const gchar *text,
                     gint        *out_count)
{
	GPtrArray *arr;
	const gchar *p;

	arr = g_ptr_array_new();
	p = text;

	while (*p != '\0') {
		/* skip whitespace */
		while (*p == ' ' || *p == '\t' || *p == '\n')
			p++;
		if (*p == '\0')
			break;

		/* single-quoted string */
		if (*p == '\'') {
			GString *s;

			s = g_string_new(NULL);
			p++;
			while (*p != '\0' && *p != '\'') {
				g_string_append_c(s, *p);
				p++;
			}
			if (*p == '\'')
				p++;
			g_ptr_array_add(arr, g_string_free(s, FALSE));
			continue;
		}

		/* double-quoted string */
		if (*p == '"') {
			GString *s;

			s = g_string_new(NULL);
			p++;
			while (*p != '\0' && *p != '"') {
				if (*p == '\\' && *(p + 1) != '\0') {
					p++;
					g_string_append_c(s, *p);
				} else {
					g_string_append_c(s, *p);
				}
				p++;
			}
			if (*p == '"')
				p++;
			g_ptr_array_add(arr, g_string_free(s, FALSE));
			continue;
		}

		/* two-character operators */
		if ((p[0] == '&' && p[1] == '&') ||
		    (p[0] == '|' && p[1] == '|') ||
		    (p[0] == '=' && p[1] == '~') ||
		    (p[0] == '=' && p[1] == '=') ||
		    (p[0] == '!' && p[1] == '='))
		{
			g_ptr_array_add(arr, g_strndup(p, 2));
			p += 2;
			continue;
		}

		/* single-character specials: ( ) ! < > */
		if (*p == '(' || *p == ')' || *p == '<' || *p == '>') {
			g_ptr_array_add(arr, g_strndup(p, 1));
			p++;
			continue;
		}
		if (*p == '!' && (*(p + 1) == ' ' || *(p + 1) == '\t' ||
		    *(p + 1) == '(' || *(p + 1) == '\0'))
		{
			g_ptr_array_add(arr, g_strndup(p, 1));
			p++;
			continue;
		}

		/* ordinary word */
		{
			const gchar *start;

			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '\n' && *p != '(' && *p != ')' &&
			       *p != '\'' && *p != '"')
			{
				/* stop before two-char operators */
				if ((p[0] == '&' && p[1] == '&') ||
				    (p[0] == '|' && p[1] == '|') ||
				    (p[0] == '=' && p[1] == '~') ||
				    (p[0] == '=' && p[1] == '=') ||
				    (p[0] == '!' && p[1] == '='))
					break;
				p++;
			}
			if (p > start)
				g_ptr_array_add(arr, g_strndup(start,
				                (gsize)(p - start)));
		}
	}

	g_ptr_array_add(arr, NULL);
	*out_count = (gint)(arr->len - 1);
	return (gchar **)g_ptr_array_free(arr, FALSE);
}

/**
 * try_double_bracket_test:
 *
 * Handles:  [[ EXPRESSION ]]
 * Extended test command with regex, glob, &&/|| support.
 * Returns TRUE if the text was a [[ ]] command.
 */
static gboolean
try_double_bracket_test(BaconShell  *self,
                        const gchar *text,
                        gint        *exit_code)
{
	BaconShellPrivate *priv;
	const gchar *p;
	const gchar *close;
	gchar *inner;
	gchar *expanded;
	gchar **tokens;
	gint count;
	DblBracketCtx ctx;
	gboolean result;

	priv = bacon_shell_get_instance_private(self);

	/* Find the start [[ */
	p = text;
	while (*p == ' ' || *p == '\t') p++;
	if (p[0] != '[' || p[1] != '[')
		return FALSE;
	if (p[2] != ' ' && p[2] != '\t')
		return FALSE;

	/* Find the closing ]] */
	close = strstr(p + 3, "]]");
	if (close == NULL)
		return FALSE;

	/* Extract content between [[ and ]] */
	inner = g_strndup(p + 3, (gsize)(close - (p + 3)));

	/* Perform variable expansion on the inner content
	 * (compound commands run before global var expansion) */
	expanded = bacon_parser_expand_variables(priv->parser, inner, priv->env);
	g_free(inner);

	/* Tilde expansion */
	{
		gchar *tilde_expanded;

		tilde_expanded = bacon_parser_expand_tilde(priv->parser, expanded);
		g_free(expanded);
		expanded = tilde_expanded;
	}

	/* Tokenise (no word splitting or glob expansion) */
	tokens = dbl_bracket_tokenise(expanded, &count);
	g_free(expanded);

	/* Empty expression is false */
	if (count == 0) {
		g_strfreev(tokens);
		*exit_code = 1;
		return TRUE;
	}

	ctx.tokens = tokens;
	ctx.count = count;
	ctx.pos = 0;

	result = dbl_eval_or(&ctx, priv->env);

	g_strfreev(tokens);
	*exit_code = result ? 0 : 1;
	return TRUE;
}

/**
 * find_matching_brace:
 * @text: text to search starting after the opening brace
 *
 * Finds the matching closing brace '}' respecting nesting,
 * quoting, and semicolons.  Returns pointer to the '}', or
 * %NULL if not found.
 */
static const gchar *
find_matching_brace(const gchar *text)
{
	const gchar *p;
	gint depth;

	p = text;
	depth = 1;

	while (*p != '\0' && depth > 0) {
		if (*p == '\'') {
			p++;
			while (*p != '\0' && *p != '\'') p++;
			if (*p == '\'') p++;
			continue;
		}
		if (*p == '"') {
			p++;
			while (*p != '\0' && *p != '"') {
				if (*p == '\\' && *(p + 1) != '\0') p++;
				p++;
			}
			if (*p == '"') p++;
			continue;
		}
		if (*p == '{') {
			depth++;
		} else if (*p == '}') {
			depth--;
			if (depth == 0)
				return p;
		}
		p++;
	}

	return NULL;
}

/**
 * find_matching_paren:
 * @text: text to search starting after the opening '('
 *
 * Finds the matching closing ')' respecting nesting and quoting.
 * Returns pointer to the ')', or %NULL if not found.
 */
static const gchar *
find_matching_paren(const gchar *text)
{
	const gchar *p;
	gint depth;
	gint case_depth;

	p = text;
	depth = 1;
	case_depth = 0;

	while (*p != '\0' && depth > 0) {
		if (*p == '\'') {
			p++;
			while (*p != '\0' && *p != '\'') p++;
			if (*p == '\'') p++;
			continue;
		}
		if (*p == '"') {
			p++;
			while (*p != '\0' && *p != '"') {
				if (*p == '\\' && *(p + 1) != '\0') p++;
				p++;
			}
			if (*p == '"') p++;
			continue;
		}
		/*
		 * Track `case ... esac` so a pattern's closing ')' is not
		 * mistaken for the ')' that closes the enclosing subshell,
		 * e.g. `( case x in a) echo a;; esac )`.
		 */
		if ((p == text || !g_ascii_isalnum((guchar)p[-1])) &&
		    strncmp(p, "case", 4) == 0 &&
		    (p[4] == ' ' || p[4] == '\t' || p[4] == '\n'))
		{
			case_depth++;
			p += 4;
			continue;
		}
		if ((p == text || !g_ascii_isalnum((guchar)p[-1])) &&
		    strncmp(p, "esac", 4) == 0 &&
		    (p[4] == '\0' || p[4] == ' ' || p[4] == '\t' ||
		     p[4] == '\n' || p[4] == ';' || p[4] == ')'))
		{
			if (case_depth > 0)
				case_depth--;
			p += 4;
			continue;
		}
		if (case_depth > 0) {
			/* Inside a case statement: '(' and ')' belong to
			 * patterns and command substitutions, not the
			 * enclosing paren, so leave depth unchanged. */
			p++;
			continue;
		}
		if (*p == '(') {
			depth++;
		} else if (*p == ')') {
			depth--;
			if (depth == 0)
				return p;
		}
		p++;
	}

	return NULL;
}

/*
 * compound_span_end:
 *
 * If @p begins a compound construct (if/for/while/until/case), return a
 * pointer just past its terminator (fi/done/esac); otherwise %NULL.
 *
 * The statement splitter uses this to copy a whole construct verbatim.
 * Without it a line like `echo hello; for i in 1 2; do echo $i; done`
 * could not be split at all: the `;` inside the loop belongs to the
 * loop, so splitting naively produced "for i in 1 2", "do echo $i" and
 * "done" as separate commands -- which is exactly what that line used
 * to do.
 */
static const gchar *
compound_span_end(const gchar *p)
{
    static const struct {
        const gchar *open;
        const gchar *close;
        gsize        len;
    } kinds[] = {
        { "if",    "fi",   2 },
        { "for",   "done", 3 },
        { "while", "done", 5 },
        { "until", "done", 5 },
        { "case",  "esac", 4 },
        { NULL, NULL, 0 }
    };
    guint i;

    while (*p == ' ' || *p == '\t')
        p++;

    for (i = 0; kinds[i].open != NULL; i++) {
        gsize len;

        len = kinds[i].len;
        if (strncmp(p, kinds[i].open, len) != 0)
            continue;
        if (p[len] != ' ' && p[len] != '\t')
            continue;

        {
            const gchar *close;

            close = find_matching_keyword(p + len, kinds[i].open,
                                          kinds[i].close);
            if (close != NULL)
                return close + strlen(kinds[i].close);
        }
    }

    return NULL;
}

/* Operator joining one top-level statement to the next. */
typedef enum {
    STMT_OP_SEQ = 0,   /* ;  or end of line */
    STMT_OP_AND,       /* && */
    STMT_OP_OR         /* || */
} StatementOp;

typedef struct {
    gchar       *text;
    StatementOp  prev_op;  /* operator that preceded this statement */
} Statement;


/*
 * split_top_level_statements:
 *
 * Splits @line into statements at top-level `;`, `&&` and `||`,
 * recording which operator preceded each so the caller can
 * short-circuit.  Quotes, backslashes, $(...), ((...)), [[...]] and
 * {...} are respected, `;;` is left alone, and a single `|` (pipe) or
 * `&` (background) is *not* a split point.
 *
 * Returns %NULL when the line holds a single statement, so the caller
 * can take its ordinary path.
 *
 * Returns: (nullable) (element-type Statement): array of statements,
 *   or %NULL. Free with the caller's loop + g_array_unref().
 */
static GArray *
split_top_level_statements(const gchar *line)
{
    GArray *parts;
    GString *cur;
    const gchar *p;
    StatementOp pending;
    gint paren = 0;
    gint bracket = 0;
    gint brace = 0;
    gboolean in_squote = FALSE;
    gboolean in_dquote = FALSE;

    /* A line with none of the statement separators cannot split.  `|`
     * and `&` also start pipes and background jobs, so this is only a
     * rejection of the split, not a claim that the line is simple. */
    if (strpbrk(line, ";&|") == NULL)
        return NULL;

    parts = g_array_new(FALSE, TRUE, sizeof(Statement));
    cur = g_string_sized_new(strlen(line));
    pending = STMT_OP_SEQ;

    p = line;
    while (*p != '\0') {
        gchar c = *p;

        if (c == '\\' && !in_squote && p[1] != '\0') {
            g_string_append_c(cur, c);
            g_string_append_c(cur, p[1]);
            p += 2;
            continue;
        }
        if (in_squote) {
            g_string_append_c(cur, c);
            if (c == '\'')
                in_squote = FALSE;
            p++;
            continue;
        }
        if (in_dquote) {
            g_string_append_c(cur, c);
            if (c == '"')
                in_dquote = FALSE;
            p++;
            continue;
        }
        if (c == '\'') { in_squote = TRUE; g_string_append_c(cur, c); p++; continue; }
        if (c == '"')  { in_dquote = TRUE; g_string_append_c(cur, c); p++; continue; }

        if (c == '[' && p[1] == '[') {
            bracket++; g_string_append_c(cur, c); g_string_append_c(cur, p[1]); p += 2; continue;
        }
        if (c == ']' && p[1] == ']' && bracket > 0) {
            bracket--; g_string_append_c(cur, c); g_string_append_c(cur, p[1]); p += 2; continue;
        }
        if (c == '(') { paren++; g_string_append_c(cur, c); p++; continue; }
        if (c == ')' && paren > 0) { paren--; g_string_append_c(cur, c); p++; continue; }
        if (c == '{') { brace++; g_string_append_c(cur, c); p++; continue; }
        if (c == '}' && brace > 0) { brace--; g_string_append_c(cur, c); p++; continue; }

        /* `;;` is the case terminator. */
        if (c == ';' && p[1] == ';') {
            g_string_append_c(cur, c); g_string_append_c(cur, p[1]); p += 2; continue;
        }

        /*
         * At the start of a statement, a compound construct is copied
         * whole so its internal `;` is not treated as a separator.
         */
        if (paren == 0 && bracket == 0 && brace == 0 &&
            cur->len == 0) {
            const gchar *span;

            span = compound_span_end(p);
            if (span != NULL) {
                g_string_append_len(cur, p, (gssize)(span - p));
                p = span;
                continue;
            }
        }

        if (paren == 0 && bracket == 0 && brace == 0) {
            StatementOp next_op;
            gsize oplen;

            next_op = STMT_OP_SEQ;
            oplen = 0;

            if (c == ';') {
                oplen = 1;
            } else if (c == '&' && p[1] == '&') {
                next_op = STMT_OP_AND;
                oplen = 2;
            } else if (c == '|' && p[1] == '|') {
                next_op = STMT_OP_OR;
                oplen = 2;
            }

            if (oplen > 0) {
                Statement st;

                st.text = g_strdup(cur->str);
                st.prev_op = pending;
                g_array_append_val(parts, st);
                g_string_truncate(cur, 0);
                pending = next_op;
                p += oplen;
                continue;
            }
        }

        g_string_append_c(cur, c);
        p++;
    }

    {
        Statement st;

        st.text = g_strdup(cur->str);
        st.prev_op = pending;
        g_array_append_val(parts, st);
    }
    g_string_free(cur, TRUE);

    /* Only interesting if it really split. */
    if (parts->len < 2) {
        guint i;

        for (i = 0; i < parts->len; i++)
            g_free(g_array_index(parts, Statement, i).text);
        g_array_unref(parts);
        return NULL;
    }

    return parts;
}

/*
 * split_top_level_semicolons:
 * @body: a command-group body (e.g. the text between ( and ) or
 *   { and })
 *
 * Splits @body on `;` characters that appear at the top level only,
 * leaving semicolons inside single/double quotes, backslash escapes,
 * $(...), ((...)), [...], and the `;;` case terminator untouched.  This
 * is the nesting-aware replacement for g_strsplit(body, ";", -1), which
 * wrongly split `( echo "a;b" )` and `( case x in a) echo a;; esac )`.
 *
 * Returns: (array zero-terminated=1): a newly allocated, %NULL-terminated
 *   array of command strings.  Free with g_strfreev().
 */
static gchar **
split_top_level_semicolons(const gchar *body)
{
	GPtrArray *parts;
	GString *cur;
	const gchar *p;
	gint paren = 0;     /* ( ... ), $( ... ), (( ... )) depth */
	gint bracket = 0;   /* [[ ... ]] depth (0 or 1) */
	gint brace = 0;     /* { ... } and ${ ... } depth */
	gboolean in_squote = FALSE;
	gboolean in_dquote = FALSE;

	g_return_val_if_fail(body != NULL, NULL);

	parts = g_ptr_array_new();
	cur = g_string_new(NULL);

	p = body;
	while (*p != '\0') {
		gchar c = *p;

		/* Backslash escape (only meaningful outside single quotes). */
		if (c == '\\' && !in_squote && p[1] != '\0') {
			g_string_append_c(cur, c);
			g_string_append_c(cur, p[1]);
			p += 2;
			continue;
		}

		if (in_squote) {
			g_string_append_c(cur, c);
			if (c == '\'')
				in_squote = FALSE;
			p++;
			continue;
		}
		if (in_dquote) {
			g_string_append_c(cur, c);
			if (c == '"')
				in_dquote = FALSE;
			p++;
			continue;
		}

		/* Not inside any quote. */
		if (c == '\'') {
			in_squote = TRUE;
			g_string_append_c(cur, c);
			p++;
			continue;
		}
		if (c == '"') {
			in_dquote = TRUE;
			g_string_append_c(cur, c);
			p++;
			continue;
		}

		/* [[ ... ]] — track so semicolons inside aren't split. */
		if (c == '[' && p[1] == '[') {
			bracket++;
			g_string_append_c(cur, c);
			g_string_append_c(cur, p[1]);
			p += 2;
			continue;
		}
		if (c == ']' && p[1] == ']' && bracket > 0) {
			bracket--;
			g_string_append_c(cur, c);
			g_string_append_c(cur, p[1]);
			p += 2;
			continue;
		}

		/* ( ... ), $( ... ), (( ... )) — paren depth. */
		if (c == '(') {
			paren++;
			g_string_append_c(cur, c);
			p++;
			continue;
		}
		if (c == ')' && paren > 0) {
			paren--;
			g_string_append_c(cur, c);
			p++;
			continue;
		}

		/* { ... } brace groups and ${ ... } parameter braces — track
		 * so semicolons inside a brace group aren't split. */
		if (c == '{') {
			brace++;
			g_string_append_c(cur, c);
			p++;
			continue;
		}
		if (c == '}' && brace > 0) {
			brace--;
			g_string_append_c(cur, c);
			p++;
			continue;
		}

		/* `;;` is the case terminator — do not split on it. */
		if (c == ';' && p[1] == ';') {
			g_string_append_c(cur, c);
			g_string_append_c(cur, p[1]);
			p += 2;
			continue;
		}

		/* Top-level single ';' splits. */
		if (c == ';' && paren == 0 && bracket == 0 && brace == 0) {
			g_ptr_array_add(parts, g_string_free(cur, FALSE));
			cur = g_string_new(NULL);
			p++;
			continue;
		}

		g_string_append_c(cur, c);
		p++;
	}

	g_ptr_array_add(parts, g_string_free(cur, FALSE));
	g_ptr_array_add(parts, NULL);

	return (gchar **)g_ptr_array_free(parts, FALSE);
}

/*
 * try_brace_group:
 *
 * Handles:  { cmd1; cmd2; cmd3; }
 * Brace group: runs commands sequentially in current shell.
 * Last exit code is the group's exit code.
 * Returns TRUE if the text was a brace group.
 */
static gboolean
try_brace_group(BaconShell  *self,
                const gchar *text,
                gint        *exit_code)
{
	const gchar *p;
	const gchar *close;
	gchar *body;
	gchar **cmds;
	gint i;

	p = text;
	while (*p == ' ' || *p == '\t') p++;

	/* Must start with '{' followed by whitespace */
	if (*p != '{')
		return FALSE;
	if (*(p + 1) != ' ' && *(p + 1) != '\t' && *(p + 1) != '\n' &&
	    *(p + 1) != ';')
		return FALSE;

	/* Find the matching '}' */
	close = find_matching_brace(p + 1);
	if (close == NULL)
		return FALSE;

	/* Extract the body between { and } */
	body = g_strndup(p + 1, (gsize)(close - (p + 1)));

	/* Split on top-level ';' and newlines, execute each */
	cmds = split_top_level_semicolons(body);
	g_free(body);

	*exit_code = 0;
	for (i = 0; cmds[i] != NULL; i++) {
		gchar *cmd;

		cmd = g_strstrip(g_strdup(cmds[i]));
		if (cmd[0] != '\0' && cmd[0] != '#')
			*exit_code = bacon_shell_execute_line(self, cmd);
		g_free(cmd);

		/* Respect break/continue/return */
		if (bacon_return_is_requested())
			break;
		if (bacon_break_get_level() > 0)
			break;
		if (bacon_continue_get_level() > 0)
			break;
	}

	g_strfreev(cmds);
	return TRUE;
}

/**
 * apply_subshell_redirections:
 *
 * Parses and applies I/O redirections from text following a subshell
 * close paren.  Called in the forked child before executing the body.
 * Handles: < file, > file, >> file, 2> file, 2>> file, 2>&N, >&N.
 */
static void
apply_subshell_redirections(const gchar *text)
{
	const gchar *p;

	p = text;
	while (*p != '\0') {
		gchar *file;
		const gchar *start;
		int fd;
		int flags;

		while (*p == ' ' || *p == '\t')
			p++;
		if (*p == '\0')
			break;

		/* 2>&N — redirect stderr to fd N */
		if (p[0] == '2' && p[1] == '>' && p[2] == '&' &&
		    g_ascii_isdigit(p[3])) {
			int target_fd;

			target_fd = p[3] - '0';
			dup2(target_fd, STDERR_FILENO);
			p += 4;
			continue;
		}

		/* 2>> file — append stderr */
		if (p[0] == '2' && p[1] == '>' && p[2] == '>') {
			p += 3;
			while (*p == ' ' || *p == '\t') p++;
			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '<' && *p != '>')
				p++;
			file = g_strndup(start, (gsize)(p - start));
			fd = open(file, O_WRONLY | O_CREAT | O_APPEND, 0644);
			if (fd >= 0) {
				dup2(fd, STDERR_FILENO);
				close(fd);
			}
			g_free(file);
			continue;
		}

		/* 2> file — redirect stderr */
		if (p[0] == '2' && p[1] == '>') {
			p += 2;
			while (*p == ' ' || *p == '\t') p++;
			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '<' && *p != '>')
				p++;
			file = g_strndup(start, (gsize)(p - start));
			fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
			if (fd >= 0) {
				dup2(fd, STDERR_FILENO);
				close(fd);
			}
			g_free(file);
			continue;
		}

		/* >> file — append stdout */
		if (p[0] == '>' && p[1] == '>') {
			p += 2;
			while (*p == ' ' || *p == '\t') p++;
			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '<' && *p != '>')
				p++;
			file = g_strndup(start, (gsize)(p - start));
			fd = open(file, O_WRONLY | O_CREAT | O_APPEND, 0644);
			if (fd >= 0) {
				dup2(fd, STDOUT_FILENO);
				close(fd);
			}
			g_free(file);
			continue;
		}

		/* >&N — redirect stdout to fd N */
		if (p[0] == '>' && p[1] == '&' && g_ascii_isdigit(p[2])) {
			int target_fd;

			target_fd = p[2] - '0';
			dup2(target_fd, STDOUT_FILENO);
			p += 3;
			continue;
		}

		/* > file — redirect stdout */
		if (p[0] == '>') {
			p += 1;
			while (*p == ' ' || *p == '\t') p++;
			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '<' && *p != '>')
				p++;
			file = g_strndup(start, (gsize)(p - start));
			flags = O_WRONLY | O_CREAT | O_TRUNC;
			fd = open(file, flags, 0644);
			if (fd >= 0) {
				dup2(fd, STDOUT_FILENO);
				close(fd);
			}
			g_free(file);
			continue;
		}

		/* < file — redirect stdin */
		if (p[0] == '<') {
			p += 1;
			while (*p == ' ' || *p == '\t') p++;
			start = p;
			while (*p != '\0' && *p != ' ' && *p != '\t' &&
			       *p != '<' && *p != '>')
				p++;
			file = g_strndup(start, (gsize)(p - start));
			fd = open(file, O_RDONLY);
			if (fd >= 0) {
				dup2(fd, STDIN_FILENO);
				close(fd);
			}
			g_free(file);
			continue;
		}

		/* Skip unknown characters */
		p++;
	}
}

/**
 * try_subshell_group:
 *
 * Handles:  ( cmd1; cmd2; cmd3 )
 *           ( cmd ) < file > file2 2>&1
 * Subshell group: forks, runs commands in child, returns child's
 * exit status.  Redirections after ) are applied to the subshell.
 * Returns TRUE if the text was a subshell group.
 */
static gboolean
try_subshell_group(BaconShell  *self,
                   const gchar *text,
                   gint        *exit_code)
{
	const gchar *p;
	const gchar *close;
	const gchar *suffix;
	gchar *body;
	gchar **cmds;
	pid_t pid;
	int status;

	p = text;
	while (*p == ' ' || *p == '\t') p++;

	/* Must start with '(' */
	if (*p != '(')
		return FALSE;

	/* Find the matching ')' */
	close = find_matching_paren(p + 1);
	if (close == NULL)
		return FALSE;

	/* Extract the body between ( and ) */
	body = g_strndup(p + 1, (gsize)(close - (p + 1)));

	/* Text after ) may contain redirections */
	suffix = close + 1;

	pid = fork();
	if (pid < 0) {
		g_warning("bacon: fork() failed: %s", g_strerror(errno));
		g_free(body);
		*exit_code = 1;
		return TRUE;
	}

	if (pid == 0) {
		/* Child: apply outer redirections, then execute body */
		gint child_exit;
		gint i;

		/* Apply redirections from text after ) */
		apply_subshell_redirections(suffix);

		cmds = split_top_level_semicolons(body);
		g_free(body);

		child_exit = 0;
		for (i = 0; cmds[i] != NULL; i++) {
			gchar *cmd;

			cmd = g_strstrip(g_strdup(cmds[i]));
			if (cmd[0] != '\0' && cmd[0] != '#')
				child_exit = bacon_shell_execute_line(self, cmd);
			g_free(cmd);
		}

		g_strfreev(cmds);
		_exit(child_exit);
	}

	/* Parent: wait for child */
	g_free(body);
	{
		pid_t result;

		do {
			result = waitpid(pid, &status, 0);
		} while (result == -1 && errno == EINTR);

		if (result > 0 && WIFEXITED(status))
			*exit_code = WEXITSTATUS(status);
		else if (result > 0 && WIFSIGNALED(status))
			*exit_code = 128 + WTERMSIG(status);
		else
			*exit_code = 1;
	}

	return TRUE;
}

/**
 * try_coproc_command:
 *
 * Handles:  coproc NAME COMMAND
 *           coproc COMMAND  (default name: COPROC)
 *
 * Creates a bidirectional pipe pair, forks and execs the command.
 * Stores read/write fd numbers in array ${NAME[0]} (read from
 * coproc stdout) and ${NAME[1]} (write to coproc stdin).
 * Stores the PID in ${NAME_PID}.
 *
 * Returns TRUE if the text was a coproc command.
 */
static gboolean
try_coproc_command(BaconShell  *self,
                   const gchar *text,
                   gint        *exit_code)
{
	BaconShellPrivate *priv;
	const gchar *p;
	const gchar *cmd_start;
	gchar *name;
	gchar *command;
	int to_child[2];   /* parent writes, child reads (child stdin) */
	int from_child[2]; /* child writes, parent reads (child stdout) */
	pid_t pid;

	priv = bacon_shell_get_instance_private(self);

	p = text;
	while (*p == ' ' || *p == '\t') p++;

	if (strncmp(p, "coproc", 6) != 0)
		return FALSE;
	if (*(p + 6) != ' ' && *(p + 6) != '\t')
		return FALSE;

	p += 6;
	while (*p == ' ' || *p == '\t') p++;

	if (*p == '\0') {
		g_warning("bacon: coproc: missing command");
		*exit_code = 1;
		return TRUE;
	}

	/*
	 * Determine if the next word is a NAME or the start of a command.
	 * A NAME is an identifier (alpha/underscore followed by alnum/underscore)
	 * followed by whitespace and then a command.
	 */
	{
		const gchar *q;

		q = p;
		if (g_ascii_isalpha(*q) || *q == '_') {
			q++;
			while (g_ascii_isalnum(*q) || *q == '_')
				q++;
			/* If followed by whitespace and more text, it's NAME COMMAND */
			if ((*q == ' ' || *q == '\t') && *(q + 1) != '\0') {
				const gchar *after;

				after = q;
				while (*after == ' ' || *after == '\t')
					after++;
				if (*after != '\0') {
					name = g_strndup(p, (gsize)(q - p));
					cmd_start = after;
				} else {
					/* Just one word — it's a command, default name */
					name = g_strdup("COPROC");
					cmd_start = p;
				}
			} else {
				/* Single word command */
				name = g_strdup("COPROC");
				cmd_start = p;
			}
		} else {
			name = g_strdup("COPROC");
			cmd_start = p;
		}
	}

	command = g_strdup(cmd_start);

	/* Create pipe pairs */
	if (pipe(to_child) < 0) {
		g_warning("bacon: coproc: pipe() failed: %s", g_strerror(errno));
		g_free(name);
		g_free(command);
		*exit_code = 1;
		return TRUE;
	}
	if (pipe(from_child) < 0) {
		g_warning("bacon: coproc: pipe() failed: %s", g_strerror(errno));
		close(to_child[0]);
		close(to_child[1]);
		g_free(name);
		g_free(command);
		*exit_code = 1;
		return TRUE;
	}

	pid = fork();
	if (pid < 0) {
		g_warning("bacon: coproc: fork() failed: %s", g_strerror(errno));
		close(to_child[0]);
		close(to_child[1]);
		close(from_child[0]);
		close(from_child[1]);
		g_free(name);
		g_free(command);
		*exit_code = 1;
		return TRUE;
	}

	if (pid == 0) {
		/* Child: wire up stdin/stdout and exec */
		close(to_child[1]);    /* close write end of to_child */
		close(from_child[0]);  /* close read end of from_child */

		dup2(to_child[0], STDIN_FILENO);
		dup2(from_child[1], STDOUT_FILENO);

		close(to_child[0]);
		close(from_child[1]);

		/* Execute via /bin/sh for complex commands */
		execlp("/bin/sh", "sh", "-c", command, (char *)NULL);
		_exit(BACON_EXIT_NOT_FOUND);
	}

	/* Parent: close child's ends */
	close(to_child[0]);
	close(from_child[1]);

	/* Store fd array: NAME[0] = read fd, NAME[1] = write fd */
	{
		GPtrArray *fds;
		gchar *pid_var;
		gchar read_fd_str[16];
		gchar write_fd_str[16];
		gchar pid_str[32];

		g_snprintf(read_fd_str, sizeof(read_fd_str), "%d", from_child[0]);
		g_snprintf(write_fd_str, sizeof(write_fd_str), "%d", to_child[1]);
		g_snprintf(pid_str, sizeof(pid_str), "%d", (int)pid);

		fds = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(fds, g_strdup(read_fd_str));
		g_ptr_array_add(fds, g_strdup(write_fd_str));
		bacon_environment_set_array(priv->env, name, fds);
		g_ptr_array_unref(fds);

		pid_var = g_strdup_printf("%s_PID", name);
		bacon_environment_set(priv->env, pid_var, pid_str);
		g_free(pid_var);
	}

	g_free(name);
	g_free(command);
	*exit_code = 0;
	return TRUE;
}

/**
 * needs_compound_continuation:
 *
 * Returns TRUE if the text starts a compound command that is not
 * yet terminated (missing fi/done/esac/}).
 */
static gboolean
needs_compound_continuation(const gchar *text)
{
    const gchar *p;

    p = text;
    while (*p == ' ' || *p == '\t') p++;

    if (strncmp(p, "if ", 3) == 0 || strncmp(p, "if\t", 3) == 0) {
        return (find_matching_keyword(p + 2, "if", "fi") == NULL);
    }
    if (strncmp(p, "for ", 4) == 0 || strncmp(p, "for\t", 4) == 0) {
        return (find_matching_keyword(p + 3, "for", "done") == NULL);
    }
    if (strncmp(p, "while ", 6) == 0 || strncmp(p, "while\t", 6) == 0) {
        return (find_matching_keyword(p + 5, "while", "done") == NULL);
    }
    if (strncmp(p, "until ", 6) == 0 || strncmp(p, "until\t", 6) == 0) {
        return (find_matching_keyword(p + 5, "until", "done") == NULL);
    }
    if (strncmp(p, "case ", 5) == 0 || strncmp(p, "case\t", 5) == 0) {
        return (find_keyword(p + 4, "esac") == NULL);
    }

    /* Brace group: { ... } */
    if (*p == '{' && (*(p + 1) == ' ' || *(p + 1) == '\t' ||
        *(p + 1) == '\n' || *(p + 1) == ';')) {
        return (find_matching_brace(p + 1) == NULL);
    }

    /* Subshell group: ( ... ) */
    if (*p == '(') {
        return (find_matching_paren(p + 1) == NULL);
    }

    return FALSE;
}

/**
 * try_compound_command:
 *
 * Detects and executes compound commands (if/for/while/until/case/[[ ]]/
 * brace groups/subshell groups/coproc/functions).
 * Returns TRUE if the text was handled as a compound command.
 */
static gboolean
try_compound_command(BaconShell  *self,
                     const gchar *text,
                     gint        *exit_code)
{
    const gchar *p;

    p = text;
    while (*p == ' ' || *p == '\t') p++;

    if (strncmp(p, "if ", 3) == 0 || strncmp(p, "if\t", 3) == 0)
        return try_if_command(self, text, exit_code);
    if (strncmp(p, "for ", 4) == 0 || strncmp(p, "for\t", 4) == 0)
        return try_for_command(self, text, exit_code);
    if (strncmp(p, "while ", 6) == 0 || strncmp(p, "while\t", 6) == 0)
        return try_while_command(self, text, exit_code);
    if (strncmp(p, "until ", 6) == 0 || strncmp(p, "until\t", 6) == 0)
        return try_while_command(self, text, exit_code);
    if (strncmp(p, "case ", 5) == 0 || strncmp(p, "case\t", 5) == 0)
        return try_case_command(self, text, exit_code);

    /* [[ extended test */
    if (p[0] == '[' && p[1] == '[' && (p[2] == ' ' || p[2] == '\t'))
        return try_double_bracket_test(self, text, exit_code);

    /* (( arithmetic command )) */
    if (p[0] == '(' && p[1] == '(') {
        const gchar *expr_start;
        const gchar *expr_end;
        gchar *expr;
        long long val;

        expr_start = p + 2;
        /* Find closing )) */
        expr_end = strstr(expr_start, "))");
        if (expr_end != NULL) {
            BaconShellPrivate *priv;

            priv = bacon_shell_get_instance_private(self);
            expr = g_strndup(expr_start,
                              (gsize)(expr_end - expr_start));
            val = bacon_parser_eval_arithmetic(priv->parser, expr,
                                               priv->env);
            g_free(expr);
            *exit_code = (val != 0) ? 0 : 1;
            return TRUE;
        }
    }

    /* Coproc — must be checked before function_def */
    if (strncmp(p, "coproc ", 7) == 0 || strncmp(p, "coproc\t", 7) == 0)
        return try_coproc_command(self, text, exit_code);

    /* Brace group: { cmd1; cmd2; } */
    if (*p == '{' && (*(p + 1) == ' ' || *(p + 1) == '\t' ||
        *(p + 1) == '\n' || *(p + 1) == ';'))
        return try_brace_group(self, text, exit_code);

    /* Subshell group: ( cmd1; cmd2 ) */
    if (*p == '(')
        return try_subshell_group(self, text, exit_code);

    /* Check for function definition: name() { ... } or function name { ... } */
    if (g_ascii_isalpha(*p) || *p == '_')
        return try_function_def(self, text, exit_code);
    if (strncmp(p, "function ", 9) == 0 || strncmp(p, "function\t", 9) == 0)
        return try_function_def(self, text, exit_code);

    return FALSE;
}

/**
 * SECTION: heredoc collection
 *
 * A single command line may contain several heredoc operators, e.g.
 * `cmd <<A <<B`.  Each operator's body is taken, in document order, from
 * the lines that follow.  The collected bodies are spliced back into the
 * line as herestrings (<<<'body' / <<<"body") so the normal execution
 * path handles them.  Only the last redirect that targets stdin is
 * ultimately read by the command, which matches bash's redirection
 * ordering.
 */

typedef struct
{
	const gchar *op_pos;   /* points at the first '<' of << */
	const gchar *end_pos;  /* points just past the delimiter token */
	gchar       *delim;    /* the delimiter word (unquoted, owned) */
	gboolean     strip_tabs;
	gboolean     literal;
} HeredocOcc;

static void
heredoc_occ_free(gpointer data)
{
	HeredocOcc *occ = data;

	g_free(occ->delim);
}

/**
 * find_all_heredocs_in_line:
 * @text: the command line text
 *
 * Scans @text for every heredoc operator (<<) outside of quotes, returning
 * them in left-to-right order.  Each entry records where the operator
 * starts, where the delimiter token ends, and the parsed delimiter
 * attributes.  Returns an empty array when none are found.
 *
 * Returns: (transfer full): a #GArray of #HeredocOcc; free with
 *     g_array_unref().
 */
static GArray *
find_all_heredocs_in_line(const gchar *text)
{
	GArray *occs;
	const gchar *p;

	occs = g_array_new(FALSE, FALSE, sizeof(HeredocOcc));
	g_array_set_clear_func(occs, heredoc_occ_free);

	p = text;
	while (*p != '\0') {
		/* Skip single-quoted strings */
		if (*p == '\'') {
			p++;
			while (*p != '\0' && *p != '\'') p++;
			if (*p == '\'') p++;
			continue;
		}
		/* Skip double-quoted strings */
		if (*p == '"') {
			p++;
			while (*p != '\0' && *p != '"') {
				if (*p == '\\' && *(p + 1) != '\0') p++;
				p++;
			}
			if (*p == '"') p++;
			continue;
		}
		/* <<< (herestring) — not a heredoc, skip */
		if (*p == '<' && *(p + 1) == '<' && *(p + 2) == '<') {
			p += 3;
			continue;
		}
		/* << (heredoc) */
		if (*p == '<' && *(p + 1) == '<') {
			const gchar *op_start;
			GString *delim;
			gboolean strip_tabs = FALSE;
			gboolean literal = FALSE;
			HeredocOcc occ;

			op_start = p;
			p += 2;

			/* <<- (tab-stripping) */
			if (*p == '-') {
				strip_tabs = TRUE;
				p++;
			}

			/* Skip whitespace between << and delimiter */
			while (*p == ' ' || *p == '\t') p++;

			if (*p == '\0')
				break;

			delim = g_string_new(NULL);

			if (*p == '"') {
				literal = TRUE;
				p++;
				while (*p != '\0' && *p != '"') {
					g_string_append_c(delim, *p);
					p++;
				}
				if (*p == '"') p++;
			} else if (*p == '\'') {
				literal = TRUE;
				p++;
				while (*p != '\0' && *p != '\'') {
					g_string_append_c(delim, *p);
					p++;
				}
				if (*p == '\'') p++;
			} else {
				while (*p != '\0' && *p != ' ' && *p != '\t' &&
				       *p != '\n' && *p != ';') {
					g_string_append_c(delim, *p);
					p++;
				}
			}

			if (delim->len == 0) {
				g_string_free(delim, TRUE);
				break;
			}

			occ.op_pos = op_start;
			occ.end_pos = p;
			occ.delim = g_string_free(delim, FALSE);
			occ.strip_tabs = strip_tabs;
			occ.literal = literal;
			g_array_append_val(occs, occ);
			continue;
		}
		p++;
	}

	return occs;
}

/**
 * quote_heredoc_body:
 * @content: the heredoc body text
 * @literal: TRUE to suppress variable expansion (single-quote)
 *
 * Quote @content for embedding as a herestring (<<<'body' or <<<"body"),
 * including the surrounding quotes.  A trailing newline is dropped since
 * the herestring form supplies its own.
 *
 * Returns: (transfer full): the quoted body
 */
static gchar *
quote_heredoc_body(const gchar *content, gboolean literal)
{
	GString *escaped;
	const gchar *c;

	escaped = g_string_new(NULL);

	for (c = content; *c != '\0'; c++) {
		if (literal) {
			/*
			 * Literal mode: the single quotes below are the whole
			 * of the suppression, which is what they mean in
			 * POSIX -- nothing expands inside '...'.
			 *
			 * This used also to backslash-escape $, ` and \,
			 * because bacon_parser_expand_variables() tracked no
			 * quote state and would otherwise have expanded them
			 * anyway.  Now that it does, the escape is not
			 * belt-and-braces but a second mechanism doing the
			 * same job -- and inside single quotes a backslash is
			 * an ordinary character, so it survived into the body
			 * and `$VAR` arrived as `\$VAR`.
			 *
			 * An embedded ' still has to be closed, escaped and
			 * reopened; that is the one thing single quotes
			 * cannot carry themselves.
			 */
			if (*c == '\'')
				g_string_append(escaped, "'\\''");
			else
				g_string_append_c(escaped, *c);
		} else {
			/* Double-quote escaping: escape ", \, ` (keep $). */
			if (*c == '"' || *c == '\\' || *c == '`')
				g_string_append_c(escaped, '\\');
			g_string_append_c(escaped, *c);
		}
	}

	/* Herestring adds its own trailing newline; drop one if present. */
	if (escaped->len > 0 && escaped->str[escaped->len - 1] == '\n')
		g_string_truncate(escaped, escaped->len - 1);

	if (literal)
		g_string_prepend_c(escaped, '\'');
	else
		g_string_prepend_c(escaped, '"');
	g_string_append_c(escaped, literal ? '\'' : '"');

	return g_string_free(escaped, FALSE);
}

/**
 * rewrite_with_heredocs_content:
 * @text: the original command line containing one or more <<DELIM
 * @occs: the heredoc occurrences found in @text
 * @bodies: (element-type gchar*): the collected bodies, parallel to @occs
 *
 * Rewrites @text, replacing each <<DELIM with a herestring holding the
 * matching collected body.  Operators are replaced in order; text between
 * and after them is preserved verbatim.
 *
 * Returns: (transfer full): the rewritten command line
 */
static gchar *
rewrite_with_heredocs_content(const gchar *text,
                               GArray       *occs,
                               GPtrArray    *bodies)
{
	GString *result;
	const gchar *cursor;
	guint i;

	result = g_string_new(NULL);
	cursor = text;

	for (i = 0; i < occs->len; i++) {
		HeredocOcc *occ;
		gchar *quoted;

		occ = &g_array_index(occs, HeredocOcc, i);

		/* Copy text before this << operator. */
		g_string_append_len(result, cursor,
		                    (gssize)(occ->op_pos - cursor));
		g_string_append(result, "<<<");

		quoted = quote_heredoc_body(g_ptr_array_index(bodies, i),
		                            occ->literal);
		g_string_append(result, quoted);
		g_free(quoted);

		cursor = occ->end_pos;
	}

	/* Append the trailing text after the last delimiter. */
	if (*cursor != '\0')
		g_string_append(result, cursor);

	return g_string_free(result, FALSE);
}

gint
bacon_shell_execute_line(BaconShell   *self,
                         const gchar *text)
{
    BaconShellPrivate *priv;
    gchar *expanded;
    gchar *var_expanded;
    gchar *pre_expansion;
    GPtrArray *pipelines;
    guint i;
    gint last_exit;
    GError *error = NULL;

    g_return_val_if_fail(BACON_IS_SHELL(self), -1);
    g_return_val_if_fail(text != NULL, -1);

    priv = bacon_shell_get_instance_private(self);

    /* Emit line-received */
    g_signal_emit(self, signals[SIGNAL_LINE_RECEIVED], 0, text);

    /*
     * Offer the line to BaconInputFilter modules before anything reads
     * it.  A filter returning non-NULL replaces the text for the rest
     * of this call; returning NULL leaves it untouched.  This chain was
     * previously never invoked from the core at all.
     */
    if (priv->module_manager != NULL && !priv->in_input_filter) {
        gchar *filtered;
        gsize  out_len = 0;

        priv->in_input_filter = TRUE;
        filtered = bacon_module_manager_dispatch_input_filter(
                       priv->module_manager, text, strlen(text), &out_len);

        if (filtered != NULL) {
            gint rc;

            /* Re-enter with the rewritten line.  The guard stays set
             * for that call so a filter cannot rewrite its own output
             * forever. */
            rc = bacon_shell_execute_line(self, filtered);
            g_free(filtered);
            priv->in_input_filter = FALSE;
            return rc;
        }

        priv->in_input_filter = FALSE;
    }

    /* Skip empty/whitespace-only lines and comments */
    {
        const gchar *p;

        p = text;
        while (*p == ' ' || *p == '\t' || *p == '\n')
            p++;
        if (*p == '\0' || *p == '#')
            return 0;
    }

    /* verbose (set -v): print the raw command before any expansion */
    if (priv->flags & BACON_FLAG_VERBOSE)
        g_printerr("%s\n", text);

    /* noexec (set -n): parse but do not execute commands */
    if (priv->flags & BACON_FLAG_NOEXEC)
        return 0;

    /* History expansion (before alias) */
    {
        gchar *hist_expanded;

        hist_expanded = bacon_parser_expand_history(priv->parser, text,
                                                     priv->history);
        expanded = expand_alias(priv, hist_expanded);
        g_free(hist_expanded);
    }

    /* Handle 'time' keyword — measure wall/user/sys time plus
     * resource usage (RSS, page faults, I/O, context switches).
     * Must be checked before compound commands so it can wrap
     * anything: pipelines, loops, functions, etc. */
    {
        const gchar *tp;

        tp = expanded;
        while (*tp == ' ' || *tp == '\t')
            tp++;

        if (strncmp(tp, "time", 4) == 0 &&
            (tp[4] == ' ' || tp[4] == '\t' || tp[4] == '\0')) {
            struct rusage ru_before;
            struct rusage ru_after;
            struct timeval wall_start;
            struct timeval wall_end;
            const gchar *rest;
            gint time_exit;
            double user_s;
            double sys_s;
            double wall_s;
            double cpu_pct;
            gint user_min;
            gint sys_min;
            gint wall_min;
            long maxrss;
            long minflt;
            long majflt;
            long inblock;
            long oublock;
            long nvcsw;
            long nivcsw;

            rest = tp + 4;
            while (*rest == ' ' || *rest == '\t')
                rest++;

            gettimeofday(&wall_start, NULL);
            getrusage(RUSAGE_CHILDREN, &ru_before);

            if (*rest != '\0')
                time_exit = bacon_shell_execute_line(self, rest);
            else
                time_exit = 0;

            getrusage(RUSAGE_CHILDREN, &ru_after);
            gettimeofday(&wall_end, NULL);

            user_s = (double)(ru_after.ru_utime.tv_sec -
                              ru_before.ru_utime.tv_sec) +
                     (double)(ru_after.ru_utime.tv_usec -
                              ru_before.ru_utime.tv_usec) / 1000000.0;
            sys_s = (double)(ru_after.ru_stime.tv_sec -
                             ru_before.ru_stime.tv_sec) +
                    (double)(ru_after.ru_stime.tv_usec -
                             ru_before.ru_stime.tv_usec) / 1000000.0;
            wall_s = (double)(wall_end.tv_sec - wall_start.tv_sec) +
                     (double)(wall_end.tv_usec -
                              wall_start.tv_usec) / 1000000.0;

            if (user_s < 0.0) user_s = 0.0;
            if (sys_s < 0.0) sys_s = 0.0;

            /* CPU percentage: (user + sys) / wall * 100 */
            if (wall_s > 0.0)
                cpu_pct = ((user_s + sys_s) / wall_s) * 100.0;
            else
                cpu_pct = 0.0;

            wall_min = (gint)(wall_s / 60.0);
            user_min = (gint)(user_s / 60.0);
            sys_min = (gint)(sys_s / 60.0);

            /* Resource usage deltas (cumulative fields) */
            maxrss = ru_after.ru_maxrss;  /* kB, max of any child */
            minflt = ru_after.ru_minflt - ru_before.ru_minflt;
            majflt = ru_after.ru_majflt - ru_before.ru_majflt;
            inblock = ru_after.ru_inblock - ru_before.ru_inblock;
            oublock = ru_after.ru_oublock - ru_before.ru_oublock;
            nvcsw = ru_after.ru_nvcsw - ru_before.ru_nvcsw;
            nivcsw = ru_after.ru_nivcsw - ru_before.ru_nivcsw;

            g_printerr("\n"
                       "real\t%dm%.3fs\n"
                       "user\t%dm%.3fs\n"
                       "sys\t%dm%.3fs\n"
                       "cpu\t%.0f%%\n"
                       "rss\t%ld kB\n"
                       "faults\t%ld minor / %ld major\n"
                       "io\t%ld read / %ld write\n"
                       "csw\t%ld voluntary / %ld involuntary\n",
                       wall_min, wall_s - (wall_min * 60.0),
                       user_min, user_s - (user_min * 60.0),
                       sys_min, sys_s - (sys_min * 60.0),
                       cpu_pct,
                       maxrss,
                       minflt, majflt,
                       inblock, oublock,
                       nvcsw, nivcsw);

            priv->last_exit_code = time_exit;
            g_free(expanded);
            return time_exit;
        }
    }

    /* Check for compound commands BEFORE variable expansion.
     * Loop bodies (for/while/until) contain $VAR references that must
     * be expanded per-iteration, not before the loop runs. */
    {
        gint compound_exit;

        if (try_compound_command(self, expanded, &compound_exit)) {
            priv->last_exit_code = compound_exit;
            g_free(expanded);
            return compound_exit;
        }
    }

    /*
     * Split a multi-statement line and run each statement separately.
     *
     * Expansion below operates on the whole line at once, so everything
     * after a `;` was expanded before anything before it had run:
     * `true; X=1; echo $X` printed empty because $X was substituted
     * while X was still unset, and `cd /tmp; pwd` reported the old
     * directory. Splitting here -- before expansion, after compound
     * detection -- gives each statement its own expansion at its own
     * execution time, which is what every other shell does.
     *
     * A compound construct is copied whole by the splitter, so its
     * internal `;` stays with it.
     *
     * C is skipped entirely. A C region's statements are separated by
     * `;` too, and splitting them sends each fragment off to its own
     * compilation -- a variable declared on one line is then undeclared
     * on the next. C lines are detected further down and handed to the
     * compiler as a unit.
     */
    if (!looks_like_c(expanded)) {
        GArray *stmts;

        stmts = split_top_level_statements(expanded);

        /*
         * Safety net: if any fragment begins with a keyword that can
         * only continue a compound (do, done, then, fi, elif, else,
         * esac), the split tore a construct apart -- most likely an
         * unterminated one that compound_span_end() could not resolve.
         * Abandon the split and let the whole line take its old path.
         */
        if (stmts != NULL) {
            guint ci;

            for (ci = 0; ci < stmts->len; ci++) {
                const gchar *frag;

                frag = g_array_index(stmts, Statement, ci).text;
                while (*frag == ' ' || *frag == '\t' || *frag == '\n')
                    frag++;

                if (g_str_has_prefix(frag, "do") ||
                    g_str_has_prefix(frag, "done") ||
                    g_str_has_prefix(frag, "then") ||
                    g_str_has_prefix(frag, "fi") ||
                    g_str_has_prefix(frag, "elif") ||
                    g_str_has_prefix(frag, "else") ||
                    g_str_has_prefix(frag, "esac")) {
                    for (ci = 0; ci < stmts->len; ci++)
                        g_free(g_array_index(stmts, Statement, ci).text);
                    g_array_unref(stmts);
                    stmts = NULL;
                    break;
                }
            }
        }

        if (stmts != NULL) {
            guint si;
            gint rc;
            gboolean stmt_was_running;

            /*
             * Mark the shell running while the list executes, the same
             * way execute_lines() does.  In -c mode this flag is FALSE
             * to begin with -- only the REPL sets it -- so using it
             * directly as the loop guard would stop after the first
             * statement.  Setting it here makes `exit` and errexit
             * observable without breaking the ordinary case.
             */
            stmt_was_running = priv->running;
            priv->running = TRUE;
            rc = priv->last_exit_code;

            for (si = 0; si < stmts->len; si++) {
                Statement *st;
                const gchar *body;

                st = &g_array_index(stmts, Statement, si);

                body = st->text;
                while (*body == ' ' || *body == '\t' || *body == '\n')
                    body++;

                if (*body == '\0')
                    continue;

                /* Short-circuit on && / || using the previous result. */
                if (st->prev_op == STMT_OP_AND && rc != 0)
                    continue;
                if (st->prev_op == STMT_OP_OR && rc == 0)
                    continue;

                rc = bacon_shell_execute_line(self, body);

                if (!priv->running)
                    break;
            }

            for (si = 0; si < stmts->len; si++)
                g_free(g_array_index(stmts, Statement, si).text);
            g_array_unref(stmts);

            /* Leave a deliberate stop standing; otherwise restore. */
            if (priv->running)
                priv->running = stmt_was_running;

            g_free(expanded);
            priv->last_exit_code = rc;
            return rc;
        }
    }

    /* Variable expansion.  Keep the pre-expansion text: an assignment
     * at the head of the line needs to hand the *unexpanded* remainder
     * back to execute_line, or `FOO=bar; echo $FOO` would print the
     * value $FOO had before the assignment ran. */
    pre_expansion = g_strdup(expanded);
    priv->unbound_error = FALSE;
    var_expanded = bacon_parser_expand_variables(priv->parser,
                                                 expanded, priv->env);
    g_free(expanded);

    /*
     * set -u: the expander raised an unbound-variable error.  bash
     * abandons the command and, non-interactively, the shell.
     */
    if (priv->unbound_error) {
        priv->unbound_error = FALSE;
        g_free(var_expanded);
        g_free(pre_expansion);
        priv->last_exit_code = 127;
        if (!(priv->flags & BACON_FLAG_INTERACTIVE))
            priv->running = FALSE;
        return 127;
    }

    /* Tilde expansion */
    {
        gchar *tilde_expanded;

        tilde_expanded = bacon_parser_expand_tilde(priv->parser, var_expanded);
        g_free(var_expanded);
        var_expanded = tilde_expanded;
    }

    /* Brace expansion */
    {
        gchar *brace_expanded;

        brace_expanded = bacon_parser_expand_braces(priv->parser, var_expanded);
        g_free(var_expanded);
        var_expanded = brace_expanded;
    }

    /* Check for simple variable assignment (FOO=bar) */
    {
        const gchar *assign_rest;
        GPtrArray   *saved;

        assign_rest = NULL;
        saved = g_ptr_array_new_with_free_func(g_free);

        if (try_variable_assignment(priv, var_expanded, &assign_rest,
                                    saved)) {
            gint rc;

            rc = 0;

            /*
             * Anything after the assignment is a command to run: either
             * a separate one (`FOO=bar; cmd`) or the command the prefix
             * applies to (`FOO=bar cmd`).  Previously the whole line was
             * consumed as the value and nothing ran at all.
             */
            {
                const gchar *raw_rest;

                /* Prefer the unexpanded remainder so it expands at its
                 * own execution time and sees the new value. */
                raw_rest = assignment_remainder(pre_expansion);
                if (raw_rest == NULL)
                    raw_rest = assign_rest;

                if (raw_rest != NULL && *raw_rest != '\0')
                    rc = bacon_shell_execute_line(self, raw_rest);
            }

            /*
             * Undo a prefix assignment.  `saved` holds name / old-value
             * / was-exported triples; a NULL old value means the
             * variable did not exist.
             */
            {
                guint si;

                for (si = 0; si + 2 < saved->len; si += 3) {
                    const gchar *sname;
                    const gchar *sval;
                    const gchar *was_exported;

                    sname = g_ptr_array_index(saved, si);
                    sval = g_ptr_array_index(saved, si + 1);
                    was_exported = g_ptr_array_index(saved, si + 2);

                    if (sval != NULL)
                        bacon_environment_set(priv->env, sname, sval);
                    else
                        bacon_environment_unset(priv->env, sname);

                    if (sval != NULL) {
                        if (was_exported != NULL)
                            bacon_environment_export(priv->env, sname);
                        else
                            bacon_environment_unexport(priv->env, sname);
                    }
                }
            }

            g_ptr_array_unref(saved);
            g_free(var_expanded);
            g_free(pre_expansion);
            priv->last_exit_code = rc;
            return rc;
        }

        g_ptr_array_unref(saved);
    }
    g_free(pre_expansion);
    pre_expansion = NULL;

    /* Check for C promotion operator: <- EXPR or VAR <- EXPR */
    {
        gint promo_exit;

        if (try_c_promotion(self, priv, var_expanded, &promo_exit)) {
            priv->last_exit_code = promo_exit;
            g_free(var_expanded);
            return promo_exit;
        }
    }

    /*
     * Check for C code: either a function call (identifier(...)) or
     * a type declaration (int x = ..., gchar *s = ..., GList *l, etc.).
     * Declarations preserve semicolons as C statement separators.
     * On compilation failure, fall through to normal shell parsing.
     */
    {
        gchar *c_code = NULL;
        gchar *rest = NULL;
        gboolean is_c = FALSE;

        if (is_c_declaration(var_expanded, &c_code, &rest)) {
            is_c = TRUE;
        } else if (is_c_expression(var_expanded, &c_code, &rest)) {
            is_c = TRUE;
        }

        if (is_c) {
            gchar *binary;

            binary = compile_c_expression(c_code);
            if (binary != NULL) {
                gchar *new_text;

                if (rest != NULL && rest[0] != '\0') {
                    new_text = g_strdup_printf("%s | %s", binary, rest);
                } else {
                    new_text = g_strdup(binary);
                }
                g_free(var_expanded);
                var_expanded = new_text;
                g_free(binary);
            }
            /* If compile failed, fall through to normal shell parsing */
            g_free(c_code);
            g_free(rest);
        }
    }

    /* Parse */
    pipelines = bacon_parser_parse(priv->parser, var_expanded, &error);

    if (pipelines == NULL) {
        g_free(var_expanded);
        if (error != NULL) {
            g_warning("Parse error: %s", error->message);
            g_error_free(error);
        }
        return -1;
    }

    /* Execute pipeline chain */
    last_exit = 0;

    for (i = 0; i < pipelines->len; i++) {
        BaconPipeline *pipeline;
        BaconPipelineOperator op;
        BaconPipelineResult *result;
        gchar *not_found_cmd;

        not_found_cmd = NULL;
        pipeline = g_ptr_array_index(pipelines, i);

        /* Check && and || short-circuiting against the previous result */
        if (i > 0) {
            BaconPipeline *prev;
            BaconPipelineOperator prev_op;

            prev = g_ptr_array_index(pipelines, i - 1);
            prev_op = bacon_pipeline_get_operator(prev);

            if (prev_op == BACON_PIPELINE_OP_AND && last_exit != 0) {
                continue;  /* skip: AND after failure */
            }
            if (prev_op == BACON_PIPELINE_OP_OR && last_exit == 0) {
                continue;  /* skip: OR after success */
            }
        }

        /* Resolve executables for each stage */
        {
            GPtrArray *stages;
            guint j;

            stages = bacon_pipeline_get_stages(pipeline);
            for (j = 0; j < stages->len; j++) {
                BaconPipelineStage *stage;
                GPtrArray *argv;
                const gchar *cmd_name;
                BaconExecutable *exec;

                stage = g_ptr_array_index(stages, j);
                argv = bacon_pipeline_stage_get_argv(stage);
                if (argv->len == 0)
                    continue;

                cmd_name = g_ptr_array_index(argv, 0);

                /* Check shell functions first */
                {
                    const gchar *func_body;

                    func_body = g_hash_table_lookup(priv->shell_funcs,
                                                     cmd_name);
                    if (func_body != NULL && stages->len == 1) {
                        /* Execute shell function body.
                         * Save/restore positional params and $# so
                         * nested function calls don't clobber them. */
                        guint ai;
                        guint new_argc;
                        GPtrArray *saved_params;
                        const gchar *saved_argc_str;
                        gchar *saved_argc;
                        gchar argc_buf[16];

                        new_argc = argv->len - 1;

                        /* Save existing positional params */
                        saved_params = g_ptr_array_new_with_free_func(
                                           g_free);
                        saved_argc_str = bacon_environment_get(
                                             priv->env, "#");
                        saved_argc = g_strdup(saved_argc_str);
                        {
                            guint old_count;

                            old_count = saved_argc != NULL
                                        ? (guint)strtoul(saved_argc,
                                                          NULL, 10)
                                        : 0;
                            for (ai = 1; ai <= old_count; ai++) {
                                gchar k[16];
                                const gchar *v;

                                g_snprintf(k, sizeof(k), "%u", ai);
                                v = bacon_environment_get(priv->env, k);
                                g_ptr_array_add(saved_params,
                                                g_strdup(v));
                            }
                        }

                        /* Set new positional params and $# */
                        g_snprintf(argc_buf, sizeof(argc_buf), "%u",
                                   new_argc);
                        bacon_environment_set(priv->env, "#", argc_buf);

                        for (ai = 1; ai < argv->len; ai++) {
                            gchar key[16];

                            g_snprintf(key, sizeof(key), "%u", ai);
                            bacon_environment_set(priv->env, key,
                                g_ptr_array_index(argv, ai));
                        }

                        last_exit = bacon_shell_execute_line(self,
                                                              func_body);
                        /* Handle return builtin */
                        if (bacon_return_is_requested()) {
                            last_exit = bacon_return_get_value();
                            bacon_return_clear();
                        }

                        /* Restore positional params */
                        for (ai = 1; ai < argv->len; ai++) {
                            gchar key[16];

                            g_snprintf(key, sizeof(key), "%u", ai);
                            bacon_environment_unset(priv->env, key);
                        }
                        if (saved_argc != NULL) {
                            bacon_environment_set(priv->env, "#",
                                                  saved_argc);
                            for (ai = 0;
                                 ai < saved_params->len; ai++) {
                                gchar k[16];

                                g_snprintf(k, sizeof(k), "%u", ai + 1);
                                bacon_environment_set(priv->env, k,
                                    g_ptr_array_index(saved_params, ai));
                            }
                        } else {
                            bacon_environment_unset(priv->env, "#");
                        }
                        g_free(saved_argc);
                        g_ptr_array_unref(saved_params);
                        goto pipeline_done;
                    }
                }

                /*
                 * A bare NAME=value standing as its own command.
                 *
                 * try_variable_assignment() only inspects the head of
                 * the line, so an assignment in any later position --
                 * `true; X=1` or a loop body's `X=1` -- fell through to
                 * command lookup and failed.  It used to fail silently;
                 * now that command-not-found is reported it would be
                 * noisy as well as wrong.
                 */
                if (argv->len == 1) {
                    const gchar *eq;

                    eq = strchr(cmd_name, '=');
                    if (eq != NULL && eq != cmd_name) {
                        const gchar *ip;
                        gboolean valid;

                        valid = (g_ascii_isalpha(cmd_name[0]) ||
                                 cmd_name[0] == '_');
                        for (ip = cmd_name; valid && ip < eq; ip++) {
                            if (!g_ascii_isalnum(*ip) && *ip != '_')
                                valid = FALSE;
                        }

                        if (valid) {
                            gchar *aname;

                            aname = g_strndup(cmd_name,
                                              (gsize)(eq - cmd_name));
                            bacon_environment_set(priv->env, aname, eq + 1);
                            if (priv->flags & BACON_FLAG_ALLEXPORT)
                                bacon_environment_export(priv->env, aname);
                            g_free(aname);
                            last_exit = 0;
                            goto pipeline_done;
                        }
                    }
                }

                exec = bacon_shell_lookup_command(self, cmd_name);
                if (exec != NULL) {
                    bacon_pipeline_stage_set_executable(stage, exec);
                    g_object_unref(exec);
                } else if (priv->module_manager != NULL) {
                    /*
                     * Command not found (no builtin, function, or
                     * PATH entry).  Do *not* report it yet: a
                     * command-interceptor module may still claim this
                     * name.  Module-provided commands such as "dbus",
                     * "gi" and "http" are never real executables, so
                     * they always land here, and dispatching the
                     * error hook now let a "did you mean?" suggestion
                     * claim the error and skip past interceptor
                     * dispatch entirely -- permanently shadowing any
                     * module command whose name happens to resemble
                     * an installed binary (dbus~gdbus, http~htop,
                     * gi~gio), while ones with no near match
                     * ("sandbox", "watch") worked by luck.
                     *
                     * Record the name and decide after the
                     * interceptors have had their refusal.
                     */
                    if (not_found_cmd == NULL)
                        not_found_cmd = g_strdup(cmd_name);
                }
            }
        }

        /* xtrace (set -x): print expanded command before execution */
        if (priv->flags & BACON_FLAG_XTRACE) {
            GPtrArray *stages;
            guint j;

            stages = bacon_pipeline_get_stages(pipeline);
            g_printerr("+ ");
            for (j = 0; j < stages->len; j++) {
                BaconPipelineStage *st;
                GPtrArray *av;
                guint k;

                if (j > 0)
                    g_printerr(" | ");
                st = g_ptr_array_index(stages, j);
                av = bacon_pipeline_stage_get_argv(st);
                for (k = 0; k < av->len; k++) {
                    if (k > 0)
                        g_printerr(" ");
                    g_printerr("%s", (const gchar *)g_ptr_array_index(av, k));
                }
            }
            g_printerr("\n");
        }

        /* Emit pre-execute */
        g_signal_emit(self, signals[SIGNAL_PRE_EXECUTE], 0, pipeline);

        /* Dispatch command interceptors (module-provided commands) */
        if (priv->module_manager != NULL) {
            gint intercept_exit;

            if (bacon_module_manager_dispatch_command_interceptor(
                    priv->module_manager, pipeline, &intercept_exit)) {
                last_exit = intercept_exit;
                goto pipeline_done;
            }
        }

        /*
         * No interceptor claimed it, so the unresolved name really is
         * unknown.  Now offer it to the error-hook chain ("did you
         * mean?"); if nothing claims that either, fall through so the
         * pipeline's own execvp failure preserves prior behaviour.
         */
        if (not_found_cmd != NULL && priv->module_manager != NULL) {
            GError *nf_err;
            gboolean claimed;

            nf_err = g_error_new(BACON_ERROR,
                                 BACON_ERROR_NOT_FOUND,
                                 "%s: command not found",
                                 not_found_cmd);
            claimed = bacon_module_manager_dispatch_error(
                          priv->module_manager, pipeline, nf_err, 127);
            g_error_free(nf_err);

            if (claimed) {
                last_exit = 127;
                goto pipeline_done;
            }

            /*
             * Nothing claimed it, so report it ourselves.  Previously
             * this fell through to fork/exec and the failure vanished:
             * an unknown command printed nothing and left $? at 0, so
             * `set -e` could not see it either.  bash prints a
             * diagnostic and exits 127.
             */
            g_printerr("bacon: %s: command not found\n", not_found_cmd);
            last_exit = 127;
            goto pipeline_done;
        }

        /* Handle background */
        if (bacon_pipeline_get_background(pipeline)) {
            pid_t bg_pid;

            bg_pid = fork();
            if (bg_pid == 0) {
                /* Child: run the pipeline and exit */
                gint exit_code;

                setpgid(0, 0);
                exit_code = bacon_pipeline_execute(pipeline, self,
                                                    &error);
                _exit(exit_code);
            } else if (bg_pid > 0) {
                gchar pid_str[16];
                guint job_id;

                setpgid(bg_pid, bg_pid);

                /* Store $! */
                g_snprintf(pid_str, sizeof(pid_str), "%d",
                           (int)bg_pid);
                bacon_environment_set(priv->env, "!", pid_str);

                /* Register with job manager */
                job_id = bacon_job_manager_add_job(
                    priv->job_manager, bg_pid, var_expanded);
                g_print("[%u] %d\n", job_id, (int)bg_pid);
                last_exit = 0;
            } else {
                g_warning("fork failed for background job: %s",
                           g_strerror(errno));
                last_exit = 1;
            }
        } else {
            /*
             * Notify BaconPipelineObserver modules (timer, notify,
             * pipelog) around execution.  Granularity is per pipeline
             * rather than truly per stage: BaconPipeline runs all its
             * stages inside bacon_pipeline_execute() and has no
             * progress callback, so every stage is announced as
             * started before the run and completed after it, with the
             * per-stage codes from BaconPipelineResult where they are
             * available.  The shipped observers only use stage 0's
             * start and the final completion, so this gives them what
             * they need without an interface change.
             */
            GPtrArray *obs_stages;
            guint      obs_i;

            obs_stages = bacon_pipeline_get_stages(pipeline);

            if (priv->module_manager != NULL && obs_stages != NULL) {
                for (obs_i = 0; obs_i < obs_stages->len; obs_i++)
                    bacon_module_manager_dispatch_pipeline_stage_started(
                        priv->module_manager, pipeline, obs_i);
            }

            last_exit = bacon_pipeline_execute(pipeline, self, &error);

            if (priv->module_manager != NULL && obs_stages != NULL) {
                for (obs_i = 0; obs_i < obs_stages->len; obs_i++)
                    bacon_module_manager_dispatch_pipeline_stage_completed(
                        priv->module_manager, pipeline, obs_i, last_exit);
            }
        }

        if (error != NULL) {
            /*
             * Offer the error-hook chain a chance to handle the
             * execution failure before falling back to the default
             * g_warning.  A claimed error suppresses the generic
             * diagnostic so a module can present a friendlier one.
             */
            gboolean claimed = FALSE;

            if (priv->module_manager != NULL) {
                claimed = bacon_module_manager_dispatch_error(
                              priv->module_manager, pipeline, error,
                              last_exit);
            }
            if (!claimed)
                g_warning("Execution error: %s", error->message);
            g_clear_error(&error);
            last_exit = 1;
        }

        /* ! prefix negates exit code */
        if (bacon_pipeline_get_negate(pipeline))
            last_exit = (last_exit == 0) ? 1 : 0;

        priv->last_exit_code = last_exit;
        g_object_notify_by_pspec(G_OBJECT(self),
                                  properties[PROP_LAST_EXIT_CODE]);

        /* Emit post-execute and command-executed */
        result = bacon_pipeline_get_result(pipeline);
        if (result != NULL) {
            g_signal_emit(self, signals[SIGNAL_POST_EXECUTE], 0, result);
            g_signal_emit(self, signals[SIGNAL_COMMAND_EXECUTED], 0, result);
        }

pipeline_done:
        op = bacon_pipeline_get_operator(pipeline);
        (void)op;
        g_free(not_found_cmd);
        not_found_cmd = NULL;

        /*
         * errexit (set -e).  This used to sit *above* the pipeline_done
         * label, so every `goto pipeline_done` -- a claimed interceptor,
         * a claimed error, a command not found, a shell function's
         * return -- silently escaped it.  `set -e; nosuchcmd; echo x`
         * printed x.  Checking it after the label means every path that
         * finishes a pipeline is subject to it.
         */
        if ((priv->flags & BACON_FLAG_ERREXIT) && last_exit != 0) {
            g_ptr_array_unref(pipelines);
            priv->running = FALSE;
            return last_exit;
        }
    }

    g_ptr_array_unref(pipelines);
    g_free(var_expanded);

    /* Reap any finished background jobs */
    bacon_job_manager_reap(priv->job_manager);

    return last_exit;
}

/* ---- Forward declarations for C block support ---- */

static void flush_c_region(BaconShell *self, GString *c_accum);

/* ---- SIGINT handler for Ctrl+C ---- */

static volatile sig_atomic_t _sigint_received = 0;

gboolean
bacon_shell_consume_interrupt(void)
{
    if (_sigint_received) {
        _sigint_received = 0;
        return TRUE;
    }
    return FALSE;
}

/*
 * Forward declarations for the module-signal self-pipe (defined below
 * install_sigint_handler): the SIGINT event hook drains pending module
 * signals, so it needs access to the dispatch entry point and the
 * shell backreference before they are defined.
 */
static int g_sig_write_fd = -1;
static BaconShell *g_signal_shell = NULL;
void bacon_shell_dispatch_pending_signals(BaconShell *self);

static void
sigint_handler(int sig)
{
    (void)sig;
    _sigint_received = 1;

    /*
     * Force readline to return immediately from its input loop.
     * rl_done is not sig_atomic_t, but a simple int write is
     * atomic on all modern platforms.  readline checks this flag
     * in its main dispatch loop and returns when it is set.
     */
    rl_done = 1;
}

/**
 * sigint_event_hook:
 *
 * Called by readline periodically (~10 times/sec) while waiting for
 * input.  If SIGINT was received, clean up readline state immediately
 * so isearch, completion, and other modal operations abort cleanly.
 */
static int
sigint_event_hook(void)
{
    if (_sigint_received) {
        _sigint_received = 0;

        /*
         * rl_free_line_state() cleans up any active isearch,
         * macro execution, or numeric argument state so Ctrl+C
         * properly aborts reverse-i-search mode.
         */
        rl_free_line_state();
        rl_cleanup_after_signal();

        /* Clear the line buffer */
        rl_replace_line("", 0);
        rl_point = rl_end = 0;

        /* Force readline to return */
        rl_done = 1;

        g_print("\n");
        rl_on_new_line();
        rl_redisplay();
    }

    /*
     * Drain any module-bound signals that arrived while readline was
     * blocking for input, so signal handlers fire promptly even when
     * the user is idle at the prompt.
     */
    if (g_signal_shell != NULL)
        bacon_shell_dispatch_pending_signals(g_signal_shell);

    return 0;
}

/**
 * install_sigint_handler:
 *
 * Installs a SIGINT handler that sets a flag and forces readline to
 * return.  We disable readline's own signal handling and use an event
 * hook for cleanup during isearch/completion.
 */
static void
install_sigint_handler(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    /* Tell readline not to install its own SIGINT handler */
    rl_catch_signals = 0;

    /*
     * Use rl_event_hook (called periodically ~10/sec while idle)
     * rather than rl_signal_event_hook (which requires
     * rl_catch_signals=1 to ever fire).
     */
    rl_event_hook = sigint_event_hook;
}

/*
 * Module-signal dispatch infrastructure.
 *
 * Raw POSIX signal handlers may only call async-signal-safe functions,
 * so a BaconSignalHandler vfunc (which may use arbitrary GObject/GLib
 * calls) cannot be invoked directly from a handler.  Instead each
 * registered signal writes its signum to a self-pipe; the REPL drains
 * the pipe from a safe context (the readline event hook and the loop
 * top) and forwards each signum to the module manager.
 */
static void
module_sig_handler(int signo)
{
    /*
     * write() is async-signal-safe.  Best-effort: if the pipe is full
     * (many signals coalesced) we simply drop the write; signals are
     * inherently coalesced anyway.
     */
    if (g_sig_write_fd >= 0) {
        int saved = errno;
        (void)!write(g_sig_write_fd, &signo, sizeof(signo));
        errno = saved;
    }
}

/*
 * The set of signals forwarded to module signal handlers.  These are
 * "user"-facing signals (SIGUSR1/2 for custom modules, SIGWINCH for
 * terminal reflow) that the shell does not otherwise rely on; the
 * job-control and SIGINT/SIGCHLD handlers in main.c are left intact.
 */
static const int module_signals[] = { SIGUSR1, SIGUSR2, SIGWINCH };

static void
install_module_signal_handlers(void)
{
    struct sigaction sa;
    gsize i;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = module_sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    for (i = 0; i < G_N_ELEMENTS(module_signals); i++)
        sigaction(module_signals[i], &sa, NULL);
}

static void
restore_module_signal_handlers(void)
{
    struct sigaction sa;
    gsize i;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);

    for (i = 0; i < G_N_ELEMENTS(module_signals); i++)
        sigaction(module_signals[i], &sa, NULL);
}

/*
 * bacon_shell_dispatch_pending_signals:
 * @self: a #BaconShell
 *
 * Drains any signums queued by the self-pipe signal handler and
 * forwards each to the module manager's signal-hook chain.  Safe to
 * call from normal (non-signal) context only; the REPL invokes it
 * from the readline event hook and at the top of each loop turn.
 *
 * Also exposed so tests can exercise dispatch without raising a real
 * signal.
 */
void
bacon_shell_dispatch_pending_signals(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    if (priv->sig_pipe[0] < 0 || priv->module_manager == NULL)
        return;

    for (;;) {
        int signo;
        ssize_t n;

        n = read(priv->sig_pipe[0], &signo, sizeof(signo));
        if (n != (ssize_t)sizeof(signo))
            break;
        bacon_module_manager_dispatch_signal(priv->module_manager, signo);
    }
}

/* ---- REPL ---- */

/* Only prompt input uses the persistent evaluator. Script regions retain
 * their standalone-process semantics, including pipelines and return codes. */
static gboolean
is_repl_c_input(BaconShell *self, const gchar *text)
{
	BaconShellPrivate *priv;
	const gchar *p;
	const gchar *end;
	const gchar *after;
	g_autofree gchar *name = NULL;
	gboolean prefix;

	priv = bacon_shell_get_instance_private(self);
	p = text;
	while (g_ascii_isspace(*p))
		p++;
	if (*p == '#')
		return g_regex_match_simple(
			"^#\\s*(include|define|undef|if|ifdef|ifndef|else|elif|endif|pragma)\\b",
			p, 0, 0);

	prefix = g_str_has_prefix(p, "++") || g_str_has_prefix(p, "--");
	if (prefix)
		p += 2;
	end = p;
	while (g_ascii_isalnum(*end) || *end == '_')
		end++;
	name = g_strndup(p, (gsize)(end - p));
	after = end;
	while (g_ascii_isspace(*after))
		after++;

	/* Keep shell functions and builtins in the shell language. C calls have
	 * parentheses attached to the name, e.g. printf("..."). */
	if (!prefix && *end != '(' &&
		(g_hash_table_contains(priv->builtins, name) ||
		 g_hash_table_contains(priv->shell_funcs, name)) &&
		!((*after == '(') &&
		  (g_str_equal(name, "if") || g_str_equal(name, "for") ||
		   g_str_equal(name, "while") || g_str_equal(name, "switch"))))
		return FALSE;
	if (g_str_has_prefix(after, "()")) {
		const gchar *body = after + 2;
		while (g_ascii_isspace(*body))
			body++;
		if (*body == '{')
			return FALSE;
	}
	if (priv->c_repl != NULL && crispy_repl_has_variable(priv->c_repl, name)) {
		if (prefix || *after == '\0' || strchr(";=+[.-*/%&|^", *after) != NULL)
			return TRUE;
	}
	return looks_like_c(text);
}

/* Delegate storage, compilation and lifetime entirely to Crispy. Never retry
 * failed native input as a shell command (or replay prior initializers). */
static void
execute_repl_c(BaconShell *self, const gchar *code)
{
	BaconShellPrivate *priv;
	g_autoptr(GError) error = NULL;

	priv = bacon_shell_get_instance_private(self);
	if (priv->flags & BACON_FLAG_NOEXEC)
		return;
	if (priv->c_repl == NULL) {
		g_autoptr(CrispyGccCompiler) compiler = NULL;
		g_autoptr(CrispyFileCache) cache = NULL;
		g_autofree gchar *cache_dir = NULL;

		compiler = crispy_gcc_compiler_new(&error);
		if (compiler == NULL) {
			g_printerr("bacon: C compiler unavailable: %s\n", error->message);
			priv->last_exit_code = 1;
			return;
		}
		cache_dir = g_build_filename(g_get_user_cache_dir(), "bacon", "c-repl", NULL);
		cache = crispy_file_cache_new_with_dir(cache_dir);
		priv->c_repl = crispy_repl_new(CRISPY_COMPILER(compiler),
			CRISPY_CACHE_PROVIDER(cache));
	}
	priv->last_exit_code = crispy_repl_eval(priv->c_repl, code, &error);
	if (error != NULL) {
		g_printerr("bacon: C evaluation failed: %s\n", error->message);
		priv->last_exit_code = 1;
	}
}

void
bacon_shell_run(BaconShell *self)
{
    BaconShellPrivate *priv;
    char *line;
    GString *repl_c_accum;
    GString *repl_shell_accum;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);
    priv->running = TRUE;
    repl_c_accum = NULL;
    repl_shell_accum = NULL;

    /* Use readline for interactive input */
    rl_initialize();

    /* Read inputrc for readline settings (vi mode, key bindings, etc.) */
    {
        const gchar *inputrc;

        inputrc = g_getenv("INPUTRC");
        if (inputrc != NULL) {
            rl_read_init_file(inputrc);
        } else {
            gchar *user_inputrc;

            user_inputrc = g_build_filename(g_get_home_dir(), ".inputrc",
                                             NULL);
            if (g_file_test(user_inputrc, G_FILE_TEST_IS_REGULAR))
                rl_read_init_file(user_inputrc);
            g_free(user_inputrc);
        }
    }

    /*
     * Re-apply set -o vi/emacs from RC / CLI after rl_initialize(),
     * which resets editing-mode to emacs.  Falls back to $VISUAL /
     * $EDITOR only when the user has not set either option.
     */
    bacon_shell_apply_readline_editing_mode(self);

    bacon_tab_complete_init(self);
    install_sigint_handler();

    /*
     * Set up the self-pipe for module signal-handler dispatch and
     * install forwarding handlers for SIGUSR1/SIGUSR2/SIGWINCH.  The
     * event hook and the REPL loop drain the pipe (see
     * bacon_shell_dispatch_pending_signals).
     */
    if (priv->module_manager != NULL) {
        if (pipe(priv->sig_pipe) == 0) {
            int flags;

            g_sig_write_fd = priv->sig_pipe[1];
            g_signal_shell = self;

            flags = fcntl(priv->sig_pipe[0], F_GETFL, 0);
            if (flags >= 0)
                (void)fcntl(priv->sig_pipe[0], F_SETFL,
                            flags | O_NONBLOCK);
            install_module_signal_handlers();
        } else {
            priv->sig_pipe[0] = -1;
            priv->sig_pipe[1] = -1;
        }
    }

    /*
     * Dispatch startup hooks AFTER readline is fully initialized.
     * This is where modules bind their keys (e.g. fzf Ctrl+R).
     * Must happen after rl_initialize() / inputrc / vi-mode setup,
     * otherwise rl_initialize() wipes the bindings.
     */
    if (priv->module_manager != NULL)
        bacon_module_manager_dispatch_startup(priv->module_manager, self);

    while (priv->running) {
        const gchar *prompt_fmt;
        gchar *prompt;

        prompt_fmt = bacon_config_get_prompt_format(priv->config);

        /* Build a simple prompt from the format string */
        {
            GString *pbuf;
            const gchar *p;

            pbuf = g_string_new(NULL);

            for (p = prompt_fmt; *p != '\0'; p++) {
                if (*p == '\\' && *(p + 1) != '\0') {
                    p++;
                    switch (*p) {
                    case 'u':
                        g_string_append(pbuf,
                                         g_get_user_name());
                        break;
                    case 'h':
                        /* Short hostname (up to first dot) */
                        {
                            const gchar *hostname;
                            const gchar *dot;

                            hostname = g_get_host_name();
                            dot = strchr(hostname, '.');
                            if (dot != NULL)
                                g_string_append_len(pbuf, hostname,
                                    (gssize)(dot - hostname));
                            else
                                g_string_append(pbuf, hostname);
                        }
                        break;
                    case 'H':
                        /* Full hostname */
                        g_string_append(pbuf,
                                         g_get_host_name());
                        break;
                    case 'w':
                        {
                            gchar *cwd;
                            const gchar *home;

                            cwd = g_get_current_dir();
                            home = g_get_home_dir();
                            if (home != NULL &&
                                g_str_has_prefix(cwd, home))
                            {
                                g_string_append_c(pbuf, '~');
                                g_string_append(pbuf,
                                    cwd + strlen(home));
                            } else {
                                g_string_append(pbuf, cwd);
                            }
                            g_free(cwd);
                        }
                        break;
                    case 'W':
                        /* Basename of CWD, or ~ if home */
                        {
                            gchar *cwd;
                            const gchar *home;

                            cwd = g_get_current_dir();
                            home = g_get_home_dir();
                            if (home != NULL &&
                                g_strcmp0(cwd, home) == 0)
                            {
                                g_string_append_c(pbuf, '~');
                            } else {
                                gchar *base;

                                base = g_path_get_basename(cwd);
                                g_string_append(pbuf, base);
                                g_free(base);
                            }
                            g_free(cwd);
                        }
                        break;
                    case '$':
                        if (getuid() == 0)
                            g_string_append_c(pbuf, '#');
                        else
                            g_string_append_c(pbuf, '$');
                        break;
                    case 'n':
                        g_string_append_c(pbuf, '\n');
                        break;
                    case 'e':
                        /* Escape character (for ANSI colors) */
                        g_string_append_c(pbuf, '\033');
                        break;
                    case '[':
                        /* Begin non-printing sequence (readline) */
                        g_string_append_c(pbuf, '\001');
                        break;
                    case ']':
                        /* End non-printing sequence (readline) */
                        g_string_append_c(pbuf, '\002');
                        break;
                    case '\\':
                        g_string_append_c(pbuf, '\\');
                        break;
                    default:
                        g_string_append_c(pbuf, '\\');
                        g_string_append_c(pbuf, *p);
                        break;
                    }
                } else {
                    g_string_append_c(pbuf, *p);
                }
            }

            prompt = g_string_free(pbuf, FALSE);
        }

        /* Append prompt segments from modules (starship, git, etc.) */
        if (priv->module_manager != NULL)
        {
            GPtrArray *segments;

            segments = bacon_module_manager_dispatch_prompt(
                           priv->module_manager, self);
            if (segments != NULL)
            {
                if (segments->len > 0)
                {
                    GString *full;
                    guint i;

                    full = g_string_new(prompt);
                    for (i = 0; i < segments->len; i++)
                        g_string_append(full,
                                        g_ptr_array_index(segments, i));

                    g_free(prompt);
                    prompt = g_string_free(full, FALSE);
                }
                g_ptr_array_unref(segments);
            }
        }

        _sigint_received = 0;

        if (repl_c_accum != NULL)
            line = readline("  ... ");
        else if (repl_shell_accum != NULL)
            line = readline("> ");
        else
            line = readline(prompt);
        g_free(prompt);

        /* Ctrl+C: full readline + state reset */
        if (_sigint_received) {
            _sigint_received = 0;

            /*
             * Thorough readline cleanup — abort isearch, macros,
             * numeric arguments, and any modal readline state.
             * This is what bash does when SIGINT interrupts input.
             */
            rl_free_line_state();
            rl_cleanup_after_signal();
            rl_replace_line("", 0);
            rl_point = rl_end = 0;

            /* Reset tab completion generator state */
            bacon_tab_complete_reset();

            g_print("\n");

            /* Discard any multi-line accumulation */
            if (repl_c_accum != NULL) {
                g_string_free(repl_c_accum, TRUE);
                repl_c_accum = NULL;
            }
            if (repl_shell_accum != NULL) {
                g_string_free(repl_shell_accum, TRUE);
                repl_shell_accum = NULL;
            }

            free(line);
            continue;
        }

        if (line == NULL) {
            /* EOF (Ctrl-D) — check ignoreeof */
            if (priv->flags & BACON_FLAG_IGNOREEOF) {
                g_print("\nUse \"exit\" to leave the shell.\n");
                free(line);
                continue;
            }

            /* Flush any accumulated */
            if (repl_shell_accum != NULL) {
                bacon_shell_execute_line(self, repl_shell_accum->str);
                g_string_free(repl_shell_accum, TRUE);
                repl_shell_accum = NULL;
            }
            if (repl_c_accum != NULL) {
                execute_repl_c(self, repl_c_accum->str);
                g_string_free(repl_c_accum, TRUE);
                repl_c_accum = NULL;
            }
            priv->running = FALSE;
            break;
        }

        if (line[0] != '\0') {
            gchar *stripped;

            /* Add to history */
            add_history(line);
            bacon_history_add(priv->history, line);

            stripped = g_strstrip(g_strdup(line));

            if (repl_c_accum != NULL) {
                g_string_append(repl_c_accum, stripped);
                g_string_append_c(repl_c_accum, '\n');
                if (!crispy_repl_needs_continuation(repl_c_accum->str)) {
                    execute_repl_c(self, repl_c_accum->str);
                    g_string_free(repl_c_accum, TRUE);
                    repl_c_accum = NULL;
                }
            } else if (repl_shell_accum != NULL) {
                /*
                 * Accumulating a compound shell command.
                 * Append this line and check if the command is complete.
                 */
                g_string_append_c(repl_shell_accum, '\n');
                g_string_append(repl_shell_accum, stripped);
                if (!needs_compound_continuation(repl_shell_accum->str)) {
                    bacon_shell_execute_line(self,
                                              repl_shell_accum->str);
                    g_string_free(repl_shell_accum, TRUE);
                    repl_shell_accum = NULL;
                }
            } else {
                /*
                 * Complete C inputs execute immediately. Crispy owns both
                 * continuation detection and session variable storage.
                 */
                if (is_repl_c_input(self, stripped))
                {
                    if (crispy_repl_needs_continuation(stripped)) {
                        repl_c_accum = g_string_new(stripped);
                        g_string_append_c(repl_c_accum, '\n');
                    } else {
                        execute_repl_c(self, stripped);
                    }
                } else if (needs_compound_continuation(stripped)) {
                    repl_shell_accum = g_string_new(stripped);
                } else {
                    /* Check for heredoc — collect body interactively.
                     * Several heredocs may appear on one line; each gets a
                     * body read in document order. */
                    {
                        GArray *occs;

                        occs = find_all_heredocs_in_line(stripped);
                        if (occs->len > 0) {
                            GPtrArray *bodies;
                            guint oi;
                            gchar *rewritten;

                            bodies = g_ptr_array_new_with_free_func(g_free);

                            for (oi = 0; oi < occs->len; oi++) {
                                HeredocOcc *occ;
                                GString *body;

                                occ = &g_array_index(occs, HeredocOcc, oi);
                                body = g_string_new(NULL);

                                /* Read continuation lines until delimiter */
                                while (TRUE) {
                                    char *hd_line;
                                    const gchar *check;
                                    gchar *trimmed;

                                    hd_line = readline("> ");
                                    if (hd_line == NULL)
                                        break;  /* EOF */

                                    check = hd_line;
                                    if (occ->strip_tabs) {
                                        while (*check == '\t')
                                            check++;
                                    }
                                    trimmed = g_strstrip(g_strdup(check));
                                    if (strcmp(trimmed, occ->delim) == 0) {
                                        g_free(trimmed);
                                        free(hd_line);
                                        break;
                                    }
                                    g_free(trimmed);

                                    if (occ->strip_tabs) {
                                        const gchar *sl;

                                        sl = hd_line;
                                        while (*sl == '\t')
                                            sl++;
                                        g_string_append(body, sl);
                                    } else {
                                        g_string_append(body, hd_line);
                                    }
                                    g_string_append_c(body, '\n');
                                    free(hd_line);
                                }

                                g_ptr_array_add(bodies,
                                    g_string_free(body, FALSE));
                            }

                            rewritten = rewrite_with_heredocs_content(
                                stripped, occs, bodies);
                            g_ptr_array_free(bodies, TRUE);
                            g_array_unref(occs);

                            bacon_shell_execute_line(self, rewritten);
                            g_free(rewritten);
                        } else {
                            g_array_unref(occs);
                            bacon_shell_execute_line(self, stripped);
                        }
                    }
                }
            }

            g_free(stripped);
        } else if (repl_shell_accum != NULL) {
            /* Empty line while accumulating shell compound — keep going */
            g_string_append_c(repl_shell_accum, '\n');
        } else if (repl_c_accum != NULL) {
            /* Empty line while accumulating — flush C region */
            execute_repl_c(self, repl_c_accum->str);
            g_string_free(repl_c_accum, TRUE);
            repl_c_accum = NULL;
        }

        free(line);

        /* Reap background jobs between prompts */
        bacon_job_manager_reap(priv->job_manager);
    }

    /*
     * Tear down the module-signal self-pipe and restore default
     * disposition for the forwarded signals before dispatching
     * shutdown hooks.
     */
    if (priv->sig_pipe[0] >= 0) {
        restore_module_signal_handlers();
        g_sig_write_fd = -1;
        g_signal_shell = NULL;
        close(priv->sig_pipe[0]);
        close(priv->sig_pipe[1]);
        priv->sig_pipe[0] = -1;
        priv->sig_pipe[1] = -1;
    }

    bacon_shell_shutdown(self);
}

void
bacon_shell_shutdown(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    if (priv->did_shutdown)
        return;
    priv->did_shutdown = TRUE;

    /*
     * Run `trap ... EXIT`.
     *
     * EXIT is signal 0, so there is no sigaction() to fire it -- the
     * shell has to do it explicitly, and nothing did: the action was
     * stored, printed by `trap -p`, and never executed.  Clear it first
     * so a trap that itself exits cannot recurse, and allow the shell to
     * keep running for the duration so the action's own statements are
     * not cut short by a stop that is already in progress.
     */
    {
        const gchar *exit_action;

        exit_action = bacon_trap_command_get_exit_action();
        if (exit_action != NULL && exit_action[0] != '\0') {
            gchar *action;
            gboolean was_running;
            gint saved_exit;

            action = g_strdup(exit_action);
            bacon_trap_command_clear_exit_action();

            was_running = priv->running;
            saved_exit = priv->last_exit_code;
            priv->running = TRUE;

            bacon_shell_execute_line(self, action);

            /* $? belongs to the command that ended the shell, not to
             * the trap. */
            priv->last_exit_code = saved_exit;
            priv->running = was_running;
            g_free(action);
        } else if (exit_action != NULL) {
            bacon_trap_command_clear_exit_action();
        }
    }

    /* Dispatch shutdown hooks */
    if (priv->module_manager != NULL)
        bacon_module_manager_dispatch_shutdown(priv->module_manager, self);

    /* Save history on exit */
    {
        GError *err = NULL;

        if (!bacon_history_save(priv->history, &err)) {
            g_warning("Failed to save history: %s", err->message);
            g_error_free(err);
        }
    }
}

/* ---- Source file ---- */

gboolean
bacon_shell_source_file(BaconShell    *self,
                        const gchar  *path,
                        GError      **error)
{
    gchar *contents;
    gchar **lines;

    g_return_val_if_fail(BACON_IS_SHELL(self), FALSE);
    g_return_val_if_fail(path != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    if (!g_file_get_contents(path, &contents, NULL, error))
        return FALSE;

    lines = g_strsplit(contents, "\n", -1);
    g_free(contents);

    bacon_shell_execute_lines(self, lines);

    g_strfreev(lines);

    return TRUE;
}

/* ---- C block/region execution ---- */

/**
 * flush_c_region:
 *
 * Compiles and executes accumulated C code using smart partitioning
 * (structs/functions at file scope, everything else in main).
 */
static void
flush_c_region(BaconShell *self, GString *c_accum)
{
    gchar *binary;

    if (c_accum == NULL || c_accum->len == 0)
        return;

    binary = compile_c_region(c_accum->str);
    if (binary != NULL) {
        bacon_shell_execute_line(self, binary);
        g_free(binary);
    }
}

gint
bacon_shell_execute_c_block(BaconShell   *self,
                            const gchar *code)
{
    gchar *binary;
    gint ret;

    g_return_val_if_fail(BACON_IS_SHELL(self), -1);
    g_return_val_if_fail(code != NULL, -1);

    binary = compile_c_region(code);
    if (binary == NULL)
        return -1;

    ret = bacon_shell_execute_line(self, binary);
    g_free(binary);

    return ret;
}

/* ---- Execute lines with C region accumulation ---- */

/*
 * TRUE if @text opens a multi-line shell compound command (if/for/
 * while/until/case) that is not closed on this line.
 *
 * needs_compound_continuation() also reports incomplete '{' and '('
 * groups, but those overlap with C block accumulation, which
 * bacon_shell_execute_lines() already handles separately.  Restricting
 * this to the shell keywords keeps the two accumulators from fighting
 * over a brace.
 */
/*
 * first_word_is_builtin:
 *
 * TRUE if @line's first word names a registered builtin.
 *
 * The C-detection heuristics look at operators, and some perfectly
 * ordinary shell lines read as C to them: `set -- a b c` scans as a
 * decrement, gets handed to gcc, and fails to compile.  A line whose
 * first word is a builtin is shell, whatever the rest of it looks like.
 */
static gboolean
first_word_is_builtin(BaconShell *self, const gchar *line)
{
    BaconShellPrivate *priv;
    const gchar *p;
    const gchar *start;
    gchar *word;
    gboolean found;

    priv = bacon_shell_get_instance_private(self);

    p = line;
    while (*p == ' ' || *p == '\t')
        p++;

    start = p;
    while (*p != '\0' && *p != ' ' && *p != '\t' && *p != ';' &&
           *p != '|' && *p != '&' && *p != '(' && *p != '<' && *p != '>')
        p++;

    if (p == start)
        return FALSE;

    word = g_strndup(start, (gsize)(p - start));
    found = g_hash_table_lookup(priv->builtins, word) != NULL;
    g_free(word);

    return found;
}

static gboolean
starts_shell_compound(const gchar *text)
{
    const gchar *p;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    if (strncmp(p, "if ", 3) != 0 && strncmp(p, "if\t", 3) != 0 &&
        strncmp(p, "for ", 4) != 0 && strncmp(p, "for\t", 4) != 0 &&
        strncmp(p, "while ", 6) != 0 && strncmp(p, "while\t", 6) != 0 &&
        strncmp(p, "until ", 6) != 0 && strncmp(p, "until\t", 6) != 0 &&
        strncmp(p, "case ", 5) != 0 && strncmp(p, "case\t", 5) != 0)
        return FALSE;

    return needs_compound_continuation(p);
}

/**
 * bacon_shell_execute_lines:
 *
 * Executes an array of lines with intelligent C region accumulation.
 * Consecutive C lines (declarations, expressions, { } blocks) are
 * compiled together as a single C program — variables persist across
 * lines, structs go to file scope, functions are callable.
 * Shell lines trigger a flush: the accumulated C compiles and runs,
 * then the shell line executes.
 */
void
bacon_shell_execute_lines(BaconShell  *self,
                          gchar     **lines)
{
    gchar **p;
    GString *c_accum;
    GString *shell_accum;
    int brace_depth;
    BaconShellPrivate *priv;
    gboolean was_running;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(lines != NULL);

    priv = bacon_shell_get_instance_private(self);

    /*
     * Mark the shell running for the duration of the script.  errexit
     * and the exit builtin stop the shell by clearing this flag, but it
     * was only ever set by the interactive REPL, so in a script file
     * nothing could observe the stop and the loop below kept executing.
     * `set -e` was therefore inert in exactly the place people put it --
     * the top of a script -- while working for a single `-c` string.
     */
    was_running = priv->running;
    priv->running = TRUE;

    c_accum = NULL;
    shell_accum = NULL;
    brace_depth = 0;

    for (p = lines; *p != NULL; p++) {
        gchar *line;

        line = g_strstrip(*p);

        /* Stopped by errexit or the exit builtin: run no further. */
        if (!priv->running)
            break;

        /*
         * Mid-compound: keep collecting until the construct closes.
         * This mirrors what the interactive REPL does with
         * repl_shell_accum; without it a script's `for`/`do`/`done`
         * lines were each dispatched as separate commands.
         */
        if (shell_accum != NULL) {
            g_string_append_c(shell_accum, '\n');
            g_string_append(shell_accum, line);
            if (!needs_compound_continuation(shell_accum->str)) {
                bacon_shell_execute_line(self, shell_accum->str);
                g_string_free(shell_accum, TRUE);
                shell_accum = NULL;
            }
            continue;
        }

        /*
         * If we're inside braces (depth > 0), always accumulate
         * regardless of content — it's all C.
         */
        if (brace_depth > 0) {
            if (c_accum == NULL)
                c_accum = g_string_new(NULL);
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            count_braces(line, &brace_depth);
            continue;
        }

        /*
         * C line continuation: if the previous accumulated line ended
         * with , or ( or \, this line is a continuation — accumulate
         * unconditionally.
         */
        if (c_accum != NULL && c_accum->len > 1) {
            gsize i = c_accum->len - 1;

            /* skip trailing newlines/spaces */
            while (i > 0 && (c_accum->str[i] == '\n' ||
                             c_accum->str[i] == ' ' ||
                             c_accum->str[i] == '\t'))
                i--;

            if (c_accum->str[i] == ',' || c_accum->str[i] == '(' ||
                c_accum->str[i] == '\\')
            {
                g_string_append(c_accum, line);
                g_string_append_c(c_accum, '\n');
                count_braces(line, &brace_depth);
                continue;
            }
        }

        /* Skip blank lines — don't break C accumulation */
        if (line[0] == '\0')
            continue;

        /* Skip comments (# with space) but not preprocessor (#include) */
        if (line[0] == '#') {
            const gchar *after = line + 1;
            while (*after == ' ' || *after == '\t')
                after++;
            /* If it starts with a preprocessor keyword, it's C */
            if (strncmp(after, "include", 7) == 0 ||
                strncmp(after, "define", 6) == 0 ||
                strncmp(after, "ifdef", 5) == 0 ||
                strncmp(after, "ifndef", 6) == 0 ||
                strncmp(after, "if", 2) == 0 ||
                strncmp(after, "else", 4) == 0 ||
                strncmp(after, "elif", 4) == 0 ||
                strncmp(after, "endif", 5) == 0 ||
                strncmp(after, "pragma", 6) == 0 ||
                strncmp(after, "undef", 5) == 0)
            {
                if (c_accum == NULL)
                    c_accum = g_string_new(NULL);
                g_string_append(c_accum, line);
                g_string_append_c(c_accum, '\n');
                continue;
            }
            /* Otherwise it's a shell comment — skip */
            continue;
        }

        /*
         * Shell compound commands (if/for/while/case/function defs)
         * must NOT be accumulated as C.  Detect them early and
         * send through execute_line.
         */

        /* An unclosed if/for/while/until/case opens a shell compound
         * spanning several lines: collect it before any C detection
         * gets a look at the body. */
        if (starts_shell_compound(line)) {
            if (c_accum != NULL) {
                flush_c_region(self, c_accum);
                g_string_free(c_accum, TRUE);
                c_accum = NULL;
                brace_depth = 0;
            }
            shell_accum = g_string_new(line);
            continue;
        }

        /* Brace group { ... } — must check BEFORE looks_like_c
         * because { starts C blocks too */
        {
            const gchar *lp;

            lp = line;
            while (*lp == ' ' || *lp == '\t') lp++;
            if (*lp == '{' && (*(lp + 1) == ' ' || *(lp + 1) == '\t' ||
                *(lp + 1) == '\n' || *(lp + 1) == ';'))
            {
                if (find_matching_brace(lp + 1) != NULL) {
                    /* Complete brace group — execute as shell */
                    if (c_accum != NULL) {
                        flush_c_region(self, c_accum);
                        g_string_free(c_accum, TRUE);
                        c_accum = NULL;
                        brace_depth = 0;
                    }
                    bacon_shell_execute_line(self, line);
                    continue;
                }
            }

            /* Subshell group ( ... ) */
            if (*lp == '(' && find_matching_paren(lp + 1) != NULL) {
                if (c_accum != NULL) {
                    flush_c_region(self, c_accum);
                    g_string_free(c_accum, TRUE);
                    c_accum = NULL;
                    brace_depth = 0;
                }
                bacon_shell_execute_line(self, line);
                continue;
            }

            /* Coproc */
            if (strncmp(lp, "coproc ", 7) == 0 ||
                strncmp(lp, "coproc\t", 7) == 0)
            {
                if (c_accum != NULL) {
                    flush_c_region(self, c_accum);
                    g_string_free(c_accum, TRUE);
                    c_accum = NULL;
                    brace_depth = 0;
                }
                bacon_shell_execute_line(self, line);
                continue;
            }
        }

        if (needs_compound_continuation(line) ||
            (g_ascii_isalpha(line[0]) || line[0] == '_'))
        {
            /* Check for function definition: name() { ... } */
            const gchar *fp = line;
            while (g_ascii_isalnum(*fp) || *fp == '_')
                fp++;
            while (*fp == ' ' || *fp == '\t')
                fp++;
            if (*fp == '(' && *(fp + 1) == ')') {
                const gchar *after = fp + 2;
                while (*after == ' ' || *after == '\t')
                    after++;
                if (*after == '{') {
                    if (c_accum != NULL) {
                        flush_c_region(self, c_accum);
                        g_string_free(c_accum, TRUE);
                        c_accum = NULL;
                        brace_depth = 0;
                    }
                    bacon_shell_execute_line(self, line);
                    continue;
                }
            }
        }

        /*
         * C expression with shell pipeline: identifier(...) | cmd
         * These must go through execute_line which splits C from shell.
         * Check before looks_like_c to avoid accumulating piped lines.
         */
        {
            gchar *c_expr = NULL;
            gchar *rest = NULL;

            if (is_c_expression(line, &c_expr, &rest)) {
                if (rest != NULL && rest[0] != '\0') {
                    /* Has a shell tail — flush accumulated C, run standalone */
                    g_free(c_expr);
                    g_free(rest);
                    if (c_accum != NULL) {
                        flush_c_region(self, c_accum);
                        g_string_free(c_accum, TRUE);
                        c_accum = NULL;
                        brace_depth = 0;
                    }
                    bacon_shell_execute_line(self, line);
                    continue;
                }
                g_free(c_expr);
                g_free(rest);
            }
        }

        /* Check if this line looks like C */
        if (!first_word_is_builtin(self, line) && looks_like_c(line)) {
            if (c_accum == NULL)
                c_accum = g_string_new(NULL);
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            count_braces(line, &brace_depth);
            continue;
        }

        /*
         * It's a shell line — flush any accumulated C first,
         * then execute the shell command.
         */
        if (c_accum != NULL) {
            flush_c_region(self, c_accum);
            g_string_free(c_accum, TRUE);
            c_accum = NULL;
            brace_depth = 0;
        }

        /* Check for heredoc: collect body from subsequent lines.  A line
         * may carry several heredocs (cmd <<A <<B); each gets a body from
         * the following lines, consumed in document order. */
        {
            GArray *occs;

            occs = find_all_heredocs_in_line(line);
            if (occs->len > 0) {
                GPtrArray *bodies;
                guint oi;
                gchar *rewritten;

                bodies = g_ptr_array_new_with_free_func(g_free);

                for (oi = 0; oi < occs->len; oi++) {
                    HeredocOcc *occ;
                    GString *body;

                    occ = &g_array_index(occs, HeredocOcc, oi);
                    body = g_string_new(NULL);

                    /* Consume subsequent lines until this delimiter. */
                    while (*(p + 1) != NULL) {
                        gchar *hd_line;
                        const gchar *check;

                        p++;
                        hd_line = *p;

                        check = hd_line;
                        if (occ->strip_tabs) {
                            while (*check == '\t')
                                check++;
                        }

                        {
                            gchar *trimmed;

                            trimmed = g_strstrip(g_strdup(check));
                            if (strcmp(trimmed, occ->delim) == 0) {
                                g_free(trimmed);
                                break;
                            }
                            g_free(trimmed);
                        }

                        if (occ->strip_tabs) {
                            const gchar *stripped_line;

                            stripped_line = hd_line;
                            while (*stripped_line == '\t')
                                stripped_line++;
                            g_string_append(body, stripped_line);
                        } else {
                            g_string_append(body, hd_line);
                        }
                        g_string_append_c(body, '\n');
                    }

                    g_ptr_array_add(bodies, g_string_free(body, FALSE));
                }

                rewritten = rewrite_with_heredocs_content(line, occs, bodies);
                g_ptr_array_free(bodies, TRUE);
                g_array_unref(occs);

                bacon_shell_execute_line(self, rewritten);
                g_free(rewritten);
                continue;
            }
            g_array_unref(occs);
        }

        bacon_shell_execute_line(self, line);
    }

    /* If the script ran to completion, leave the running flag as we
     * found it; if something stopped the shell, let that stand. */
    if (priv->running)
        priv->running = was_running;

    /* An unterminated compound at EOF: run what we have so the user
     * sees a real parse error rather than silence. */
    if (shell_accum != NULL) {
        g_warning("bacon: unterminated compound command");
        bacon_shell_execute_line(self, shell_accum->str);
        g_string_free(shell_accum, TRUE);
    }

    /* Flush any remaining accumulated C */
    if (c_accum != NULL) {
        if (brace_depth > 0)
            g_warning("bacon: unterminated C block (missing '}')");
        flush_c_region(self, c_accum);
        g_string_free(c_accum, TRUE);
    }
}

/* ---- Property getters/setters ---- */

BaconEnvironment *
bacon_shell_get_environment(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);

    return priv->env;
}

BaconHistory *
bacon_shell_get_history(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);

    return priv->history;
}

BaconJobManager *
bacon_shell_get_job_manager(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);

    return priv->job_manager;
}


void
bacon_shell_notify_directory_changed(BaconShell  *self,
                                     const gchar *old_path,
                                     const gchar *new_path)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));
    g_return_if_fail(new_path != NULL);

    priv = bacon_shell_get_instance_private(self);

    g_signal_emit(self, signals[SIGNAL_DIRECTORY_CHANGED], 0, new_path);

    if (priv->module_manager != NULL)
        bacon_module_manager_dispatch_directory_changed(
            priv->module_manager, old_path, new_path);
}

BaconModuleManager *
bacon_shell_get_module_manager(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);

    return priv->module_manager;
}

BaconConfig *
bacon_shell_get_config(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), NULL);

    priv = bacon_shell_get_instance_private(self);

    return priv->config;
}

BaconFlags
bacon_shell_get_flags(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), BACON_FLAG_NONE);

    priv = bacon_shell_get_instance_private(self);

    return priv->flags;
}

void
bacon_shell_set_flags(BaconShell *self,
                      BaconFlags  flags)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    if (priv->flags != flags) {
        priv->flags = flags;
        g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_FLAGS]);
    }
}

/**
 * bacon_shell_apply_readline_editing_mode:
 * @self: a #BaconShell
 *
 * Applies the shell's vi/emacs preference to GNU readline.  See the
 * header for the precedence (explicit set -o, then $VISUAL/$EDITOR).
 */
void
bacon_shell_apply_readline_editing_mode(BaconShell *self)
{
    BaconShellPrivate *priv;
    const gchar *editor;
    gboolean bind_vi;
    gboolean bind_emacs;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);
    bind_vi = FALSE;
    bind_emacs = FALSE;

    /*
     * readline may not have been initialised yet (RC files run before
     * the REPL).  rl_initialize() is idempotent and does not touch
     * the terminal.
     */
    rl_initialize();

    if (priv->flags & BACON_FLAG_VI) {
        bind_vi = TRUE;
    } else if (priv->flags & BACON_FLAG_EMACS) {
        bind_emacs = TRUE;
    } else {
        editor = bacon_environment_get(priv->env, "VISUAL");
        if (editor == NULL)
            editor = bacon_environment_get(priv->env, "EDITOR");
        if (editor != NULL &&
            (strstr(editor, "vi") != NULL || strstr(editor, "nvim") != NULL))
            bind_vi = TRUE;
    }

    if (bind_vi) {
        rl_variable_bind("editing-mode", "vi");
        rl_set_keymap_from_edit_mode();
    } else if (bind_emacs) {
        rl_variable_bind("editing-mode", "emacs");
        rl_set_keymap_from_edit_mode();
    }
}

gint
bacon_shell_get_last_exit_code(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_val_if_fail(BACON_IS_SHELL(self), -1);

    priv = bacon_shell_get_instance_private(self);

    return priv->last_exit_code;
}

void
bacon_shell_set_last_exit_code(BaconShell *self,
                               gint       code)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    if (priv->last_exit_code != code) {
        priv->last_exit_code = code;
        g_object_notify_by_pspec(G_OBJECT(self),
                                  properties[PROP_LAST_EXIT_CODE]);
    }
}

void
bacon_shell_quit(BaconShell *self)
{
    BaconShellPrivate *priv;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);

    priv->running = FALSE;

    if (priv->main_loop != NULL && g_main_loop_is_running(priv->main_loop)) {
        g_main_loop_quit(priv->main_loop);
    }
}

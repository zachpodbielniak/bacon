/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-shell.c - Top-level shell object implementation */

#define CRSH_COMPILATION
#include "crsh-shell.h"
#include "crsh-environment.h"
#include "crsh-history.h"
#include "crsh-job-manager.h"
#include "crsh-config.h"
#include "crsh-parser.h"
#include "crsh-pipeline.h"
#include "crsh-pipeline-stage.h"
#include "crsh-io-context.h"
#include "crsh-glob.h"
#include "../interfaces/crsh-executable.h"
#include "../commands/crsh-command.h"
#include "../executables/crsh-external-command.h"
#include "../module/crsh-module-manager.h"
#include "../boxed/crsh-pipeline-result.h"
#include "../crsh-types.h"

#include <stdio.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

/**
 * SECTION:crsh-shell
 * @title: CrshShell
 * @short_description: Top-level shell object
 *
 * #CrshShell is the central object of the Crispy Shell.  It owns the
 * environment, history, job manager, module manager, parser, and
 * configuration, and provides the main REPL loop as well as single-line
 * execution.
 */

typedef struct _CrshShellPrivate CrshShellPrivate;

struct _CrshShellPrivate
{
    CrshEnvironment   *env;
    CrshHistory       *history;
    CrshJobManager    *job_manager;
    CrshModuleManager *module_manager;
    CrshParser        *parser;
    CrshConfig        *config;
    GMainLoop         *main_loop;

    GHashTable        *aliases;       /* gchar* -> gchar* */
    GHashTable        *builtins;      /* gchar* -> CrshCommand* */
    GPtrArray         *function_dirs; /* (element-type gchar*) */

    CrshFlags          flags;
    gint               last_exit_code;
    gboolean           running;
};

struct _CrshShell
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

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(CrshShell, crsh_shell, G_TYPE_OBJECT)

/* ---- Property accessors ---- */

static void
crsh_shell_get_property(GObject    *object,
                         guint       prop_id,
                         GValue     *value,
                         GParamSpec *pspec)
{
    CrshShellPrivate *priv;

    priv = crsh_shell_get_instance_private(CRSH_SHELL(object));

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
crsh_shell_set_property(GObject      *object,
                         guint         prop_id,
                         const GValue *value,
                         GParamSpec   *pspec)
{
    CrshShellPrivate *priv;

    priv = crsh_shell_get_instance_private(CRSH_SHELL(object));

    switch (prop_id) {
    case PROP_FLAGS:
        priv->flags = (CrshFlags)g_value_get_uint(value);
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
crsh_shell_dispose(GObject *object)
{
    CrshShellPrivate *priv;

    priv = crsh_shell_get_instance_private(CRSH_SHELL(object));

    g_clear_object(&priv->env);
    g_clear_object(&priv->history);
    g_clear_object(&priv->job_manager);
    g_clear_object(&priv->module_manager);
    g_clear_object(&priv->parser);
    g_clear_object(&priv->config);

    if (priv->main_loop != NULL) {
        g_main_loop_unref(priv->main_loop);
        priv->main_loop = NULL;
    }

    G_OBJECT_CLASS(crsh_shell_parent_class)->dispose(object);
}

static void
crsh_shell_finalize(GObject *object)
{
    CrshShellPrivate *priv;

    priv = crsh_shell_get_instance_private(CRSH_SHELL(object));

    g_hash_table_destroy(priv->aliases);
    g_hash_table_destroy(priv->builtins);
    g_ptr_array_unref(priv->function_dirs);

    G_OBJECT_CLASS(crsh_shell_parent_class)->finalize(object);
}

/* ---- Class init ---- */

static void
crsh_shell_class_init(CrshShellClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->get_property = crsh_shell_get_property;
    object_class->set_property = crsh_shell_set_property;
    object_class->dispose = crsh_shell_dispose;
    object_class->finalize = crsh_shell_finalize;

    /**
     * CrshShell:environment:
     *
     * The shell's environment variable manager.
     */
    properties[PROP_ENVIRONMENT] =
        g_param_spec_object("environment",
                             "Environment",
                             "The shell environment",
                             CRSH_TYPE_ENVIRONMENT,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * CrshShell:history:
     *
     * The shell's command history.
     */
    properties[PROP_HISTORY] =
        g_param_spec_object("history",
                             "History",
                             "The command history",
                             CRSH_TYPE_HISTORY,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * CrshShell:job-manager:
     *
     * The shell's background job manager.
     */
    properties[PROP_JOB_MANAGER] =
        g_param_spec_object("job-manager",
                             "Job Manager",
                             "The background job manager",
                             CRSH_TYPE_JOB_MANAGER,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * CrshShell:module-manager:
     *
     * The shell's module manager.
     */
    properties[PROP_MODULE_MANAGER] =
        g_param_spec_object("module-manager",
                             "Module Manager",
                             "The module manager",
                             CRSH_TYPE_MODULE_MANAGER,
                             G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);

    /**
     * CrshShell:flags:
     *
     * Flags controlling shell behavior.
     */
    properties[PROP_FLAGS] =
        g_param_spec_uint("flags",
                           "Flags",
                           "Shell behavior flags",
                           0, G_MAXUINT, CRSH_FLAG_NONE,
                           G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);

    /**
     * CrshShell:last-exit-code:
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
     * CrshShell::command-executed:
     * @self: the shell
     * @result: the #CrshPipelineResult
     *
     * Emitted after a command pipeline finishes execution.
     */
    signals[SIGNAL_COMMAND_EXECUTED] =
        g_signal_new("command-executed",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      CRSH_TYPE_PIPELINE_RESULT);

    /**
     * CrshShell::directory-changed:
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
     * CrshShell::pre-execute:
     * @self: the shell
     * @pipeline: the #CrshPipeline about to be executed
     *
     * Emitted before a pipeline is executed.
     */
    signals[SIGNAL_PRE_EXECUTE] =
        g_signal_new("pre-execute",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      CRSH_TYPE_PIPELINE);

    /**
     * CrshShell::post-execute:
     * @self: the shell
     * @result: the #CrshPipelineResult
     *
     * Emitted after a pipeline finishes execution.
     */
    signals[SIGNAL_POST_EXECUTE] =
        g_signal_new("post-execute",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      CRSH_TYPE_PIPELINE_RESULT);

    /**
     * CrshShell::line-received:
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
crsh_shell_init(CrshShell *self)
{
    CrshShellPrivate *priv;

    priv = crsh_shell_get_instance_private(self);

    priv->aliases = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_free);
    priv->builtins = g_hash_table_new_full(g_str_hash, g_str_equal,
                                            g_free, g_object_unref);
    priv->function_dirs = g_ptr_array_new_with_free_func(g_free);

    priv->flags = CRSH_FLAG_NONE;
    priv->last_exit_code = 0;
    priv->running = FALSE;
}

/* ---- Constructor ---- */

CrshShell *
crsh_shell_new(CrshFlags flags)
{
    CrshShell *self;
    CrshShellPrivate *priv;
    gchar *history_path;
    gchar *config_path;
    gchar *func_dir;

    self = g_object_new(CRSH_TYPE_SHELL,
                         "flags", (guint)flags,
                         NULL);
    priv = crsh_shell_get_instance_private(self);

    /* Create sub-objects */
    priv->env = crsh_environment_new();
    priv->config = crsh_config_new();

    /* Load config from XDG path */
    config_path = g_build_filename(g_get_user_config_dir(),
                                    "crsh", "config", NULL);
    {
        GError *err = NULL;

        crsh_config_load(priv->config, config_path, &err);
        if (err != NULL) {
            g_warning("Failed to load config: %s", err->message);
            g_error_free(err);
        }
    }
    g_free(config_path);

    /* History */
    history_path = g_build_filename(g_get_home_dir(),
                                     ".crsh", "history", NULL);
    priv->history = crsh_history_new(
        history_path,
        crsh_config_get_history_size(priv->config));
    g_free(history_path);

    {
        GError *err = NULL;

        crsh_history_load(priv->history, &err);
        if (err != NULL) {
            g_warning("Failed to load history: %s", err->message);
            g_error_free(err);
        }
    }

    priv->job_manager = crsh_job_manager_new();
    priv->module_manager = crsh_module_manager_new();
    priv->parser = crsh_parser_new(self);
    priv->main_loop = g_main_loop_new(NULL, FALSE);

    /* Default function directories */
    func_dir = g_build_filename(g_get_home_dir(),
                                 ".crsh", "functions", NULL);
    g_ptr_array_add(priv->function_dirs, func_dir);

    return self;
}

/* ---- Alias management ---- */

const gchar *
crsh_shell_get_alias(CrshShell   *self,
                      const gchar *name)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = crsh_shell_get_instance_private(self);

    return g_hash_table_lookup(priv->aliases, name);
}

void
crsh_shell_set_alias(CrshShell   *self,
                      const gchar *name,
                      const gchar *value)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(value != NULL);

    priv = crsh_shell_get_instance_private(self);

    g_hash_table_replace(priv->aliases, g_strdup(name), g_strdup(value));
}

void
crsh_shell_remove_alias(CrshShell   *self,
                         const gchar *name)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));
    g_return_if_fail(name != NULL);

    priv = crsh_shell_get_instance_private(self);

    g_hash_table_remove(priv->aliases, name);
}

/* ---- Builtin management ---- */

void
crsh_shell_register_builtin(CrshShell   *self,
                              const gchar *name,
                              CrshCommand *command)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(CRSH_IS_COMMAND(command));

    priv = crsh_shell_get_instance_private(self);

    g_hash_table_replace(priv->builtins, g_strdup(name),
                          g_object_ref(command));
}

/* ---- Command lookup ---- */

/**
 * find_in_path:
 * @name: a command name
 * @env: the shell environment
 *
 * Searches for @name in the PATH environment variable.
 *
 * Returns: (transfer full) (nullable): the full path to the
 *     executable, or %NULL if not found.  Free with g_free().
 */
static gchar *
find_in_path(const gchar     *name,
             CrshEnvironment *env)
{
    const gchar *path_env;
    gchar **dirs;
    gchar **p;
    gchar *result;

    /* If name contains a /, treat it as a path */
    if (strchr(name, '/') != NULL) {
        if (g_file_test(name, G_FILE_TEST_IS_EXECUTABLE))
            return g_strdup(name);
        return NULL;
    }

    path_env = crsh_environment_get(env, "PATH");
    if (path_env == NULL)
        return NULL;

    dirs = g_strsplit(path_env, ":", -1);
    result = NULL;

    for (p = dirs; *p != NULL; p++) {
        gchar *full;

        full = g_build_filename(*p, name, NULL);
        if (g_file_test(full, G_FILE_TEST_IS_EXECUTABLE)) {
            result = full;
            break;
        }
        g_free(full);
    }

    g_strfreev(dirs);

    return result;
}

CrshExecutable *
crsh_shell_lookup_command(CrshShell   *self,
                           const gchar *name)
{
    CrshShellPrivate *priv;
    CrshCommand *builtin;
    gchar *path;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = crsh_shell_get_instance_private(self);

    /* 1. Check builtins */
    builtin = g_hash_table_lookup(priv->builtins, name);
    if (builtin != NULL) {
        return CRSH_EXECUTABLE(g_object_ref(builtin));
    }

    /* 2. Check function directories (look for .crsh scripts) */
    {
        guint i;

        for (i = 0; i < priv->function_dirs->len; i++) {
            const gchar *dir;
            gchar *func_path;

            dir = g_ptr_array_index(priv->function_dirs, i);
            func_path = g_build_filename(dir, name, NULL);

            if (g_file_test(func_path, G_FILE_TEST_IS_REGULAR)) {
                /* TODO: return a CrshCrispyCommand for the function file */
                g_free(func_path);
                break;
            }
            g_free(func_path);
        }
    }

    /* 3. Search PATH for external command */
    path = find_in_path(name, priv->env);
    if (path != NULL) {
        CrshExternalCommand *ext;

        ext = crsh_external_command_new(path);
        g_free(path);

        return CRSH_EXECUTABLE(ext);
    }

    return NULL;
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
expand_alias(CrshShellPrivate *priv, const gchar *text)
{
    const gchar *space;
    gchar *first_word;
    const gchar *alias_val;

    /* Skip leading whitespace */
    while (*text == ' ' || *text == '\t')
        text++;

    if (*text == '\0')
        return g_strdup(text);

    /* Extract first word */
    space = text;
    while (*space != '\0' && *space != ' ' && *space != '\t')
        space++;

    first_word = g_strndup(text, (gsize)(space - text));
    alias_val = g_hash_table_lookup(priv->aliases, first_word);
    g_free(first_word);

    if (alias_val != NULL) {
        /* Replace the first word with the alias expansion */
        return g_strconcat(alias_val, space, NULL);
    }

    return g_strdup(text);
}

gint
crsh_shell_execute_line(CrshShell   *self,
                         const gchar *text)
{
    CrshShellPrivate *priv;
    gchar *expanded;
    gchar *var_expanded;
    GPtrArray *pipelines;
    guint i;
    gint last_exit;
    GError *error = NULL;

    g_return_val_if_fail(CRSH_IS_SHELL(self), -1);
    g_return_val_if_fail(text != NULL, -1);

    priv = crsh_shell_get_instance_private(self);

    /* Emit line-received */
    g_signal_emit(self, signals[SIGNAL_LINE_RECEIVED], 0, text);

    /* Skip empty/whitespace-only lines */
    {
        const gchar *p;

        p = text;
        while (*p == ' ' || *p == '\t' || *p == '\n')
            p++;
        if (*p == '\0')
            return 0;
    }

    /* Alias expansion */
    expanded = expand_alias(priv, text);

    /* Variable expansion */
    var_expanded = crsh_parser_expand_variables(priv->parser,
                                                 expanded, priv->env);
    g_free(expanded);

    /* Tilde expansion */
    {
        gchar *tilde_expanded;

        tilde_expanded = crsh_parser_expand_tilde(priv->parser, var_expanded);
        g_free(var_expanded);
        var_expanded = tilde_expanded;
    }

    /* Parse */
    pipelines = crsh_parser_parse(priv->parser, var_expanded, &error);
    g_free(var_expanded);

    if (pipelines == NULL) {
        if (error != NULL) {
            g_warning("Parse error: %s", error->message);
            g_error_free(error);
        }
        return -1;
    }

    /* Execute pipeline chain */
    last_exit = 0;

    for (i = 0; i < pipelines->len; i++) {
        CrshPipeline *pipeline;
        CrshPipelineOperator op;
        CrshPipelineResult *result;

        pipeline = g_ptr_array_index(pipelines, i);

        /* Check && and || short-circuiting against the previous result */
        if (i > 0) {
            CrshPipeline *prev;
            CrshPipelineOperator prev_op;

            prev = g_ptr_array_index(pipelines, i - 1);
            prev_op = crsh_pipeline_get_operator(prev);

            if (prev_op == CRSH_PIPELINE_OP_AND && last_exit != 0) {
                continue;  /* skip: AND after failure */
            }
            if (prev_op == CRSH_PIPELINE_OP_OR && last_exit == 0) {
                continue;  /* skip: OR after success */
            }
        }

        /* Resolve executables for each stage */
        {
            GPtrArray *stages;
            guint j;

            stages = crsh_pipeline_get_stages(pipeline);
            for (j = 0; j < stages->len; j++) {
                CrshPipelineStage *stage;
                GPtrArray *argv;
                const gchar *cmd_name;
                CrshExecutable *exec;

                stage = g_ptr_array_index(stages, j);
                argv = crsh_pipeline_stage_get_argv(stage);
                if (argv->len == 0)
                    continue;

                cmd_name = g_ptr_array_index(argv, 0);
                exec = crsh_shell_lookup_command(self, cmd_name);
                if (exec != NULL) {
                    crsh_pipeline_stage_set_executable(stage, exec);
                    g_object_unref(exec);
                }
            }
        }

        /* Emit pre-execute */
        g_signal_emit(self, signals[SIGNAL_PRE_EXECUTE], 0, pipeline);

        /* Handle background */
        if (crsh_pipeline_get_background(pipeline)) {
            /* TODO: fork to background, register with job manager */
            last_exit = crsh_pipeline_execute(pipeline, self, &error);
        } else {
            last_exit = crsh_pipeline_execute(pipeline, self, &error);
        }

        if (error != NULL) {
            g_warning("Execution error: %s", error->message);
            g_clear_error(&error);
            last_exit = 1;
        }

        priv->last_exit_code = last_exit;
        g_object_notify_by_pspec(G_OBJECT(self),
                                  properties[PROP_LAST_EXIT_CODE]);

        /* Emit post-execute and command-executed */
        result = crsh_pipeline_get_result(pipeline);
        if (result != NULL) {
            g_signal_emit(self, signals[SIGNAL_POST_EXECUTE], 0, result);
            g_signal_emit(self, signals[SIGNAL_COMMAND_EXECUTED], 0, result);
        }

        op = crsh_pipeline_get_operator(pipeline);
        (void)op;
    }

    g_ptr_array_unref(pipelines);

    /* Reap any finished background jobs */
    crsh_job_manager_reap(priv->job_manager);

    return last_exit;
}

/* ---- REPL ---- */

void
crsh_shell_run(CrshShell *self)
{
    CrshShellPrivate *priv;
    char *line;

    g_return_if_fail(CRSH_IS_SHELL(self));

    priv = crsh_shell_get_instance_private(self);
    priv->running = TRUE;

    /* Use readline for interactive input */
    rl_initialize();

    while (priv->running) {
        const gchar *prompt_fmt;
        gchar *prompt;

        prompt_fmt = crsh_config_get_prompt_format(priv->config);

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
                        g_string_append(pbuf,
                                         g_get_host_name());
                        break;
                    case 'w':
                        {
                            gchar *cwd;

                            cwd = g_get_current_dir();
                            g_string_append(pbuf, cwd);
                            g_free(cwd);
                        }
                        break;
                    case '$':
                        if (getuid() == 0)
                            g_string_append_c(pbuf, '#');
                        else
                            g_string_append_c(pbuf, '$');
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

        line = readline(prompt);
        g_free(prompt);

        if (line == NULL) {
            /* EOF (Ctrl-D) */
            priv->running = FALSE;
            break;
        }

        /* Skip empty lines */
        if (line[0] != '\0') {
            /* Add to readline history */
            add_history(line);

            /* Add to our history */
            crsh_history_add(priv->history, line);

            /* Execute */
            crsh_shell_execute_line(self, line);
        }

        free(line);

        /* Reap background jobs between prompts */
        crsh_job_manager_reap(priv->job_manager);
    }

    /* Save history on exit */
    {
        GError *err = NULL;

        if (!crsh_history_save(priv->history, &err)) {
            g_warning("Failed to save history: %s", err->message);
            g_error_free(err);
        }
    }
}

/* ---- Source file ---- */

gboolean
crsh_shell_source_file(CrshShell    *self,
                        const gchar  *path,
                        GError      **error)
{
    gchar *contents;
    gchar **lines;
    gchar **p;

    g_return_val_if_fail(CRSH_IS_SHELL(self), FALSE);
    g_return_val_if_fail(path != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    if (!g_file_get_contents(path, &contents, NULL, error))
        return FALSE;

    lines = g_strsplit(contents, "\n", -1);
    g_free(contents);

    for (p = lines; *p != NULL; p++) {
        gchar *line;

        line = g_strstrip(*p);
        if (line[0] == '\0' || line[0] == '#')
            continue;

        crsh_shell_execute_line(self, line);
    }

    g_strfreev(lines);

    return TRUE;
}

/* ---- Property getters/setters ---- */

CrshEnvironment *
crsh_shell_get_environment(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);

    priv = crsh_shell_get_instance_private(self);

    return priv->env;
}

CrshHistory *
crsh_shell_get_history(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);

    priv = crsh_shell_get_instance_private(self);

    return priv->history;
}

CrshJobManager *
crsh_shell_get_job_manager(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);

    priv = crsh_shell_get_instance_private(self);

    return priv->job_manager;
}

CrshModuleManager *
crsh_shell_get_module_manager(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);

    priv = crsh_shell_get_instance_private(self);

    return priv->module_manager;
}

CrshConfig *
crsh_shell_get_config(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), NULL);

    priv = crsh_shell_get_instance_private(self);

    return priv->config;
}

CrshFlags
crsh_shell_get_flags(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), CRSH_FLAG_NONE);

    priv = crsh_shell_get_instance_private(self);

    return priv->flags;
}

void
crsh_shell_set_flags(CrshShell *self,
                      CrshFlags  flags)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));

    priv = crsh_shell_get_instance_private(self);

    if (priv->flags != flags) {
        priv->flags = flags;
        g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_FLAGS]);
    }
}

gint
crsh_shell_get_last_exit_code(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_val_if_fail(CRSH_IS_SHELL(self), -1);

    priv = crsh_shell_get_instance_private(self);

    return priv->last_exit_code;
}

void
crsh_shell_set_last_exit_code(CrshShell *self,
                               gint       code)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));

    priv = crsh_shell_get_instance_private(self);

    if (priv->last_exit_code != code) {
        priv->last_exit_code = code;
        g_object_notify_by_pspec(G_OBJECT(self),
                                  properties[PROP_LAST_EXIT_CODE]);
    }
}

void
crsh_shell_quit(CrshShell *self)
{
    CrshShellPrivate *priv;

    g_return_if_fail(CRSH_IS_SHELL(self));

    priv = crsh_shell_get_instance_private(self);

    priv->running = FALSE;

    if (priv->main_loop != NULL && g_main_loop_is_running(priv->main_loop)) {
        g_main_loop_quit(priv->main_loop);
    }
}

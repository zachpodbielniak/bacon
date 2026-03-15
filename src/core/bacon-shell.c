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
#include "../interfaces/bacon-executable.h"
#include "../commands/bacon-command.h"
#include "../executables/bacon-external-command.h"
#include "../module/bacon-module-manager.h"
#include "../boxed/bacon-pipeline-result.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

/**
 * SECTION:bacon-shell
 * @title: BaconShell
 * @short_description: Top-level shell object
 *
 * #BaconShell is the central object of the Bourne-Ascended C Orchestrated Nutshell.  It owns the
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
    GMainLoop         *main_loop;

    GHashTable        *aliases;       /* gchar* -> gchar* */
    GHashTable        *builtins;      /* gchar* -> BaconCommand* */
    GPtrArray         *function_dirs; /* (element-type gchar*) */

    BaconFlags          flags;
    gint               last_exit_code;
    gboolean           running;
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
    g_ptr_array_unref(priv->function_dirs);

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
    priv->function_dirs = g_ptr_array_new_with_free_func(g_free);

    priv->flags = BACON_FLAG_NONE;
    priv->last_exit_code = 0;
    priv->running = FALSE;
}

/* ---- Constructor ---- */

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
    priv->main_loop = g_main_loop_new(NULL, FALSE);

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
             BaconEnvironment *env)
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

    path_env = bacon_environment_get(env, "PATH");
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

    /* 2. Check function directories (look for .bacon scripts) */
    {
        guint i;

        for (i = 0; i < priv->function_dirs->len; i++) {
            const gchar *dir;
            gchar *func_path;

            dir = g_ptr_array_index(priv->function_dirs, i);
            func_path = g_build_filename(dir, name, NULL);

            if (g_file_test(func_path, G_FILE_TEST_IS_REGULAR)) {
                /* TODO: return a BaconCrispyCommand for the function file */
                g_free(func_path);
                break;
            }
            g_free(func_path);
        }
    }

    /* 3. Search PATH for external command */
    path = find_in_path(name, priv->env);
    if (path != NULL) {
        BaconExternalCommand *ext;

        ext = bacon_external_command_new(path);
        g_free(path);

        return BACON_EXECUTABLE(ext);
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
expand_alias(BaconShellPrivate *priv, const gchar *text)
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

/* ---- Variable assignment detection ---- */

/**
 * try_variable_assignment:
 * @priv: shell private data
 * @text: the (expanded) input line
 *
 * Checks if the input is a simple variable assignment (NAME=value).
 * If so, sets the variable in the shell environment and returns %TRUE.
 */
static gboolean
try_variable_assignment(BaconShellPrivate *priv, const gchar *text)
{
    const gchar *p;
    const gchar *id_start;
    gchar *name;
    gchar *value;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Must start with alpha or underscore */
    if (!g_ascii_isalpha(*p) && *p != '_')
        return FALSE;

    id_start = p;
    while (g_ascii_isalnum(*p) || *p == '_')
        p++;

    /* Must be followed by = with no space */
    if (*p != '=' || p == id_start)
        return FALSE;

    name = g_strndup(id_start, (gsize)(p - id_start));
    p++;  /* skip = */

    /* Strip surrounding quotes from value if present */
    {
        GString *val;
        const gchar *end;

        val = g_string_new(NULL);
        end = text + strlen(text);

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
            } else {
                g_string_append_c(val, *p);
                p++;
            }
        }

        value = g_string_free(val, FALSE);
    }

    bacon_environment_set(priv->env, name, value);
    g_free(name);
    g_free(value);

    return TRUE;
}

/* ---- C expression REPL ---- */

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

/**
 * compile_c_expression:
 * @expr: the C expression text
 *
 * Wraps the expression in a main() function, compiles it, and
 * returns the path to the compiled binary.  Results are cached by
 * expression hash.
 *
 * Returns: (transfer full) (nullable): path to the compiled binary,
 *     or %NULL on compilation failure.
 */
static gchar *
compile_c_expression(const gchar *expr)
{
    gchar *cache_dir;
    GChecksum *checksum;
    const gchar *hash;
    gchar *binary_path;
    gchar *source_path;
    gchar *source_code;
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

    /* Hash the expression for cache key */
    checksum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(checksum, (const guchar *)expr, -1);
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

    /* Generate source wrapping the expression in main() */
    source_code = g_strdup_printf(
        "/* Auto-generated by bacon C expression REPL */\n"
        "#include <glib.h>\n"
        "#include <glib-object.h>\n"
        "#include <gio/gio.h>\n"
        "#include <stdio.h>\n"
        "#include <stdlib.h>\n"
        "#include <string.h>\n"
        "\n"
        "int main(int argc, char **argv) {\n"
        "    (void)argc; (void)argv;\n"
        "    %s;\n"
        "    return 0;\n"
        "}\n", expr);

    if (!g_file_set_contents(source_path, source_code, -1, &err)) {
        g_warning("bacon: failed to write C source: %s", err->message);
        g_error_free(err);
        g_free(source_code);
        g_free(source_path);
        g_free(binary_path);
        g_free(cache_dir);
        g_checksum_free(checksum);
        return NULL;
    }
    g_free(source_code);

    /* Compile: gcc -std=gnu89 -O2 $(pkg-config ...) -o binary source */
    compile_cmd = g_strdup_printf(
        "gcc -std=gnu89 -O2 "
        "$(pkg-config --cflags --libs glib-2.0 gobject-2.0 gio-2.0) "
        "-o '%s' '%s' 2>&1",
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

    if (!ok || !g_spawn_check_exit_status(exit_status, NULL)) {
        /* Print compiler errors so user can see what went wrong */
        if (std_err != NULL && std_err[0] != '\0') {
            g_printerr("%s", std_err);
        }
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

gint
bacon_shell_execute_line(BaconShell   *self,
                         const gchar *text)
{
    BaconShellPrivate *priv;
    gchar *expanded;
    gchar *var_expanded;
    GPtrArray *pipelines;
    guint i;
    gint last_exit;
    GError *error = NULL;

    g_return_val_if_fail(BACON_IS_SHELL(self), -1);
    g_return_val_if_fail(text != NULL, -1);

    priv = bacon_shell_get_instance_private(self);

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
    var_expanded = bacon_parser_expand_variables(priv->parser,
                                                 expanded, priv->env);
    g_free(expanded);

    /* Tilde expansion */
    {
        gchar *tilde_expanded;

        tilde_expanded = bacon_parser_expand_tilde(priv->parser, var_expanded);
        g_free(var_expanded);
        var_expanded = tilde_expanded;
    }

    /* Check for simple variable assignment (FOO=bar) */
    if (try_variable_assignment(priv, var_expanded)) {
        g_free(var_expanded);
        return 0;
    }

    /*
     * Check for C expression (e.g. g_print("hello") | tr a-z A-Z).
     * If the line starts with identifier( ... ), try to compile
     * and run it as an inline C expression.  On compilation failure,
     * fall through to normal shell parsing.
     */
    {
        gchar *c_expr = NULL;
        gchar *rest = NULL;

        if (is_c_expression(var_expanded, &c_expr, &rest)) {
            gchar *binary;

            binary = compile_c_expression(c_expr);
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
            g_free(c_expr);
            g_free(rest);
        }
    }

    /* Parse */
    pipelines = bacon_parser_parse(priv->parser, var_expanded, &error);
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
        BaconPipeline *pipeline;
        BaconPipelineOperator op;
        BaconPipelineResult *result;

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
                exec = bacon_shell_lookup_command(self, cmd_name);
                if (exec != NULL) {
                    bacon_pipeline_stage_set_executable(stage, exec);
                    g_object_unref(exec);
                }
            }
        }

        /* Emit pre-execute */
        g_signal_emit(self, signals[SIGNAL_PRE_EXECUTE], 0, pipeline);

        /* Handle background */
        if (bacon_pipeline_get_background(pipeline)) {
            /* TODO: fork to background, register with job manager */
            last_exit = bacon_pipeline_execute(pipeline, self, &error);
        } else {
            last_exit = bacon_pipeline_execute(pipeline, self, &error);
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
        result = bacon_pipeline_get_result(pipeline);
        if (result != NULL) {
            g_signal_emit(self, signals[SIGNAL_POST_EXECUTE], 0, result);
            g_signal_emit(self, signals[SIGNAL_COMMAND_EXECUTED], 0, result);
        }

        op = bacon_pipeline_get_operator(pipeline);
        (void)op;
    }

    g_ptr_array_unref(pipelines);

    /* Reap any finished background jobs */
    bacon_job_manager_reap(priv->job_manager);

    return last_exit;
}

/* ---- REPL ---- */

void
bacon_shell_run(BaconShell *self)
{
    BaconShellPrivate *priv;
    char *line;

    g_return_if_fail(BACON_IS_SHELL(self));

    priv = bacon_shell_get_instance_private(self);
    priv->running = TRUE;

    /* Use readline for interactive input */
    rl_initialize();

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
            bacon_history_add(priv->history, line);

            /* Execute */
            bacon_shell_execute_line(self, line);
        }

        free(line);

        /* Reap background jobs between prompts */
        bacon_job_manager_reap(priv->job_manager);
    }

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
    gchar **p;

    g_return_val_if_fail(BACON_IS_SHELL(self), FALSE);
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

        bacon_shell_execute_line(self, line);
    }

    g_strfreev(lines);

    return TRUE;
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

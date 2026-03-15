/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-bash-eval.c - bash() helper for running bash commands */

#define CRSH_COMPILATION
#include "crsh-bash-eval.h"
#include "../interfaces/crsh-executable.h"
#include "../boxed/crsh-bash-result.h"

#include <gio/gio.h>
#include <string.h>
#include <sys/wait.h>

/**
 * SECTION:crsh-bash-eval
 * @title: CrshBashEval
 * @short_description: Execute commands via bash
 *
 * #CrshBashEval wraps a command string and runs it via `bash -c`.
 * It implements #CrshExecutable for pipeline integration and also
 * provides static convenience functions for quick one-shot execution.
 */

struct _CrshBashEval
{
    GObject  parent_instance;
    gchar   *command;
};

/* --- CrshExecutable interface --- */

static gint
crsh_bash_eval_execute(CrshExecutable  *executable,
                       gint             argc,
                       gchar          **argv,
                       GInputStream    *stdin_stream,
                       GOutputStream   *stdout_stream,
                       GOutputStream   *stderr_stream,
                       GError         **error)
{
    CrshBashEval *self;
    gchar *child_argv[4];
    gint exit_status = 0;
    gboolean ok;

    (void)argc;
    (void)argv;
    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = CRSH_BASH_EVAL(executable);

    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"-c";
    child_argv[2] = self->command;
    child_argv[3] = NULL;

    ok = g_spawn_sync(NULL, child_argv, NULL,
                      G_SPAWN_SEARCH_PATH |
                      G_SPAWN_CHILD_INHERITS_STDIN,
                      NULL, NULL,
                      NULL, NULL,
                      &exit_status, error);

    if (!ok)
        return -1;

    if (WIFEXITED(exit_status))
        return WEXITSTATUS(exit_status);

    return exit_status;
}

static const gchar *
crsh_bash_eval_get_name(CrshExecutable *executable)
{
    (void)executable;
    return "bash";
}

static const gchar *
crsh_bash_eval_get_description(CrshExecutable *executable)
{
    CrshBashEval *self;

    self = CRSH_BASH_EVAL(executable);
    return self->command;
}

static gboolean
crsh_bash_eval_supports_pipe_input(CrshExecutable *executable)
{
    (void)executable;
    return TRUE;
}

static void
crsh_bash_eval_executable_iface_init(CrshExecutableInterface *iface)
{
    iface->execute             = crsh_bash_eval_execute;
    iface->get_name            = crsh_bash_eval_get_name;
    iface->get_description     = crsh_bash_eval_get_description;
    iface->supports_pipe_input = crsh_bash_eval_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_FINAL_TYPE_WITH_CODE(CrshBashEval, crsh_bash_eval, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_EXECUTABLE,
                          crsh_bash_eval_executable_iface_init))

enum
{
    BASH_PROP_0,
    BASH_PROP_COMMAND,
    BASH_N_PROPERTIES
};

static GParamSpec *bash_properties[BASH_N_PROPERTIES] = { NULL, };

static void
crsh_bash_eval_get_property(GObject    *object,
                            guint       prop_id,
                            GValue     *value,
                            GParamSpec *pspec)
{
    CrshBashEval *self;

    self = CRSH_BASH_EVAL(object);

    switch (prop_id) {
    case BASH_PROP_COMMAND:
        g_value_set_string(value, self->command);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_bash_eval_set_property(GObject      *object,
                            guint         prop_id,
                            const GValue *value,
                            GParamSpec   *pspec)
{
    CrshBashEval *self;

    self = CRSH_BASH_EVAL(object);

    switch (prop_id) {
    case BASH_PROP_COMMAND:
        g_free(self->command);
        self->command = g_value_dup_string(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_bash_eval_finalize(GObject *object)
{
    CrshBashEval *self;

    self = CRSH_BASH_EVAL(object);
    g_free(self->command);

    G_OBJECT_CLASS(crsh_bash_eval_parent_class)->finalize(object);
}

static void
crsh_bash_eval_class_init(CrshBashEvalClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize     = crsh_bash_eval_finalize;
    object_class->get_property = crsh_bash_eval_get_property;
    object_class->set_property = crsh_bash_eval_set_property;

    bash_properties[BASH_PROP_COMMAND] =
        g_param_spec_string("command", "Command",
                            "The bash command string to execute",
                            NULL,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, BASH_N_PROPERTIES,
                                      bash_properties);
}

static void
crsh_bash_eval_init(CrshBashEval *self)
{
    self->command = NULL;
}

CrshBashEval *
crsh_bash_eval_new(const gchar *command)
{
    g_return_val_if_fail(command != NULL, NULL);

    return g_object_new(CRSH_TYPE_BASH_EVAL,
                        "command", command,
                        NULL);
}

const gchar *
crsh_bash_eval_get_command(CrshBashEval *self)
{
    g_return_val_if_fail(CRSH_IS_BASH_EVAL(self), NULL);
    return self->command;
}

/* --- Static convenience functions --- */

CrshBashResult *
crsh_bash(const gchar *command)
{
    gchar *child_argv[4];
    gint exit_status = 0;
    gchar *out_text = NULL;
    gchar *err_text = NULL;
    gint code;

    g_return_val_if_fail(command != NULL, NULL);

    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"-c";
    child_argv[2] = (gchar *)command;
    child_argv[3] = NULL;

    if (!g_spawn_sync(NULL, child_argv, NULL,
                      G_SPAWN_SEARCH_PATH,
                      NULL, NULL,
                      &out_text, &err_text,
                      &exit_status, NULL)) {
        return crsh_bash_result_new(NULL, NULL, -1);
    }

    if (WIFEXITED(exit_status))
        code = WEXITSTATUS(exit_status);
    else
        code = exit_status;

    {
        CrshBashResult *result;

        result = crsh_bash_result_new(out_text, err_text, code);
        g_free(out_text);
        g_free(err_text);
        return result;
    }
}

gchar *
crsh_bash_output(const gchar *command)
{
    CrshBashResult *result;
    gchar *output;
    const gchar *text;

    result = crsh_bash(command);
    if (result == NULL)
        return g_strdup("");

    text = crsh_bash_result_get_stdout_text(result);
    output = g_strdup(text != NULL ? text : "");
    crsh_bash_result_free(result);

    g_strstrip(output);
    return output;
}

gint
crsh_bash_status(const gchar *command)
{
    CrshBashResult *result;
    gint code;

    result = crsh_bash(command);
    if (result == NULL)
        return -1;

    code = crsh_bash_result_get_exit_code(result);
    crsh_bash_result_free(result);

    return code;
}

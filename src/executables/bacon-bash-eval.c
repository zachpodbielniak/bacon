/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bash-eval.c - bash() helper for running bash commands */

#define BACON_COMPILATION
#include "bacon-bash-eval.h"
#include "../interfaces/bacon-executable.h"
#include "../boxed/bacon-bash-result.h"

#include <gio/gio.h>
#include <string.h>
#include <sys/wait.h>

/**
 * SECTION:bacon-bash-eval
 * @title: BaconBashEval
 * @short_description: Execute commands via bash
 *
 * #BaconBashEval wraps a command string and runs it via `bash -c`.
 * It implements #BaconExecutable for pipeline integration and also
 * provides static convenience functions for quick one-shot execution.
 */

struct _BaconBashEval
{
    GObject  parent_instance;
    gchar   *command;
};

/* --- BaconExecutable interface --- */

static gint
bacon_bash_eval_execute(BaconExecutable  *executable,
                       gint             argc,
                       gchar          **argv,
                       GInputStream    *stdin_stream,
                       GOutputStream   *stdout_stream,
                       GOutputStream   *stderr_stream,
                       GError         **error)
{
    BaconBashEval *self;
    gchar *child_argv[4];
    gint exit_status = 0;
    gboolean ok;

    (void)argc;
    (void)argv;
    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = BACON_BASH_EVAL(executable);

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
bacon_bash_eval_get_name(BaconExecutable *executable)
{
    (void)executable;
    return "bash";
}

static const gchar *
bacon_bash_eval_get_description(BaconExecutable *executable)
{
    BaconBashEval *self;

    self = BACON_BASH_EVAL(executable);
    return self->command;
}

static gboolean
bacon_bash_eval_supports_pipe_input(BaconExecutable *executable)
{
    (void)executable;
    return TRUE;
}

static void
bacon_bash_eval_executable_iface_init(BaconExecutableInterface *iface)
{
    iface->execute             = bacon_bash_eval_execute;
    iface->get_name            = bacon_bash_eval_get_name;
    iface->get_description     = bacon_bash_eval_get_description;
    iface->supports_pipe_input = bacon_bash_eval_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconBashEval, bacon_bash_eval, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_EXECUTABLE,
                          bacon_bash_eval_executable_iface_init))

enum
{
    BASH_PROP_0,
    BASH_PROP_COMMAND,
    BASH_N_PROPERTIES
};

static GParamSpec *bash_properties[BASH_N_PROPERTIES] = { NULL, };

static void
bacon_bash_eval_get_property(GObject    *object,
                            guint       prop_id,
                            GValue     *value,
                            GParamSpec *pspec)
{
    BaconBashEval *self;

    self = BACON_BASH_EVAL(object);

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
bacon_bash_eval_set_property(GObject      *object,
                            guint         prop_id,
                            const GValue *value,
                            GParamSpec   *pspec)
{
    BaconBashEval *self;

    self = BACON_BASH_EVAL(object);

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
bacon_bash_eval_finalize(GObject *object)
{
    BaconBashEval *self;

    self = BACON_BASH_EVAL(object);
    g_free(self->command);

    G_OBJECT_CLASS(bacon_bash_eval_parent_class)->finalize(object);
}

static void
bacon_bash_eval_class_init(BaconBashEvalClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize     = bacon_bash_eval_finalize;
    object_class->get_property = bacon_bash_eval_get_property;
    object_class->set_property = bacon_bash_eval_set_property;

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
bacon_bash_eval_init(BaconBashEval *self)
{
    self->command = NULL;
}

BaconBashEval *
bacon_bash_eval_new(const gchar *command)
{
    g_return_val_if_fail(command != NULL, NULL);

    return g_object_new(BACON_TYPE_BASH_EVAL,
                        "command", command,
                        NULL);
}

const gchar *
bacon_bash_eval_get_command(BaconBashEval *self)
{
    g_return_val_if_fail(BACON_IS_BASH_EVAL(self), NULL);
    return self->command;
}

/* --- Static convenience functions --- */

BaconBashResult *
bacon_bash(const gchar *command)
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
        return bacon_bash_result_new(NULL, NULL, -1);
    }

    if (WIFEXITED(exit_status))
        code = WEXITSTATUS(exit_status);
    else
        code = exit_status;

    {
        BaconBashResult *result;

        result = bacon_bash_result_new(out_text, err_text, code);
        g_free(out_text);
        g_free(err_text);
        return result;
    }
}

gchar *
bacon_bash_output(const gchar *command)
{
    BaconBashResult *result;
    gchar *output;
    const gchar *text;

    result = bacon_bash(command);
    if (result == NULL)
        return g_strdup("");

    text = bacon_bash_result_get_stdout_text(result);
    output = g_strdup(text != NULL ? text : "");
    bacon_bash_result_free(result);

    g_strstrip(output);
    return output;
}

gint
bacon_bash_status(const gchar *command)
{
    BaconBashResult *result;
    gint code;

    result = bacon_bash(command);
    if (result == NULL)
        return -1;

    code = bacon_bash_result_get_exit_code(result);
    bacon_bash_result_free(result);

    return code;
}

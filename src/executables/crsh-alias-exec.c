/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-alias-exec.c - Alias expansion and re-execution */

#define CRSH_COMPILATION
#include "crsh-alias-exec.h"
#include "../interfaces/crsh-executable.h"
#include "../crsh-types.h"

#include <gio/gio.h>
#include <string.h>
#include <sys/wait.h>

/**
 * SECTION:crsh-alias-exec
 * @title: CrshAliasExec
 * @short_description: Alias expansion executable
 *
 * #CrshAliasExec wraps an alias definition and implements the
 * #CrshExecutable interface.  On execution, it expands the alias
 * text and re-parses/re-executes the resulting command.
 *
 * In a fully connected shell, the expanded text would be fed back
 * into the shell's parser.  For now, expansion is executed via
 * bash -c as a reasonable default.
 */

struct _CrshAliasExec
{
    GObject  parent_instance;
    gchar   *name;
    gchar   *expansion;
};

/* --- CrshExecutable interface --- */

static gint
crsh_alias_exec_execute(CrshExecutable  *executable,
                        gint             argc,
                        gchar          **argv,
                        GInputStream    *stdin_stream,
                        GOutputStream   *stdout_stream,
                        GOutputStream   *stderr_stream,
                        GError         **error)
{
    CrshAliasExec *self;
    GString *cmd;
    gchar *child_argv[4];
    gint exit_status = 0;
    gboolean ok;
    gint i;

    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = CRSH_ALIAS_EXEC(executable);

    /*
     * Build the expanded command: replace the alias name (argv[0])
     * with the expansion text, then append remaining arguments.
     */
    cmd = g_string_new(self->expansion);
    for (i = 1; i < argc; i++) {
        g_string_append_c(cmd, ' ');
        /* Quote arguments that contain spaces */
        if (strchr(argv[i], ' ') != NULL) {
            g_string_append_c(cmd, '\'');
            g_string_append(cmd, argv[i]);
            g_string_append_c(cmd, '\'');
        } else {
            g_string_append(cmd, argv[i]);
        }
    }

    /*
     * In a full implementation, the expanded text would be fed
     * back into CrshShell's parse/execute pipeline.  For now,
     * we execute via bash.
     */
    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"-c";
    child_argv[2] = cmd->str;
    child_argv[3] = NULL;

    ok = g_spawn_sync(NULL, child_argv, NULL,
                      G_SPAWN_SEARCH_PATH |
                      G_SPAWN_CHILD_INHERITS_STDIN,
                      NULL, NULL,
                      NULL, NULL,
                      &exit_status, error);

    g_string_free(cmd, TRUE);

    if (!ok)
        return -1;

    if (WIFEXITED(exit_status))
        return WEXITSTATUS(exit_status);

    return exit_status;
}

static const gchar *
crsh_alias_exec_iface_get_name(CrshExecutable *executable)
{
    CrshAliasExec *self;

    self = CRSH_ALIAS_EXEC(executable);
    return self->name;
}

static const gchar *
crsh_alias_exec_get_description(CrshExecutable *executable)
{
    CrshAliasExec *self;

    self = CRSH_ALIAS_EXEC(executable);
    return self->expansion;
}

static gboolean
crsh_alias_exec_supports_pipe_input(CrshExecutable *executable)
{
    (void)executable;
    return TRUE;
}

static void
crsh_alias_exec_executable_iface_init(CrshExecutableInterface *iface)
{
    iface->execute             = crsh_alias_exec_execute;
    iface->get_name            = crsh_alias_exec_iface_get_name;
    iface->get_description     = crsh_alias_exec_get_description;
    iface->supports_pipe_input = crsh_alias_exec_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_FINAL_TYPE_WITH_CODE(CrshAliasExec, crsh_alias_exec, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_EXECUTABLE,
                          crsh_alias_exec_executable_iface_init))

enum
{
    ALIAS_PROP_0,
    ALIAS_PROP_NAME,
    ALIAS_PROP_EXPANSION,
    ALIAS_N_PROPERTIES
};

static GParamSpec *alias_properties[ALIAS_N_PROPERTIES] = { NULL, };

static void
crsh_alias_exec_get_property(GObject    *object,
                             guint       prop_id,
                             GValue     *value,
                             GParamSpec *pspec)
{
    CrshAliasExec *self;

    self = CRSH_ALIAS_EXEC(object);

    switch (prop_id) {
    case ALIAS_PROP_NAME:
        g_value_set_string(value, self->name);
        break;
    case ALIAS_PROP_EXPANSION:
        g_value_set_string(value, self->expansion);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_alias_exec_set_property(GObject      *object,
                             guint         prop_id,
                             const GValue *value,
                             GParamSpec   *pspec)
{
    CrshAliasExec *self;

    self = CRSH_ALIAS_EXEC(object);

    switch (prop_id) {
    case ALIAS_PROP_NAME:
        g_free(self->name);
        self->name = g_value_dup_string(value);
        break;
    case ALIAS_PROP_EXPANSION:
        g_free(self->expansion);
        self->expansion = g_value_dup_string(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_alias_exec_finalize(GObject *object)
{
    CrshAliasExec *self;

    self = CRSH_ALIAS_EXEC(object);
    g_free(self->name);
    g_free(self->expansion);

    G_OBJECT_CLASS(crsh_alias_exec_parent_class)->finalize(object);
}

static void
crsh_alias_exec_class_init(CrshAliasExecClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize     = crsh_alias_exec_finalize;
    object_class->get_property = crsh_alias_exec_get_property;
    object_class->set_property = crsh_alias_exec_set_property;

    alias_properties[ALIAS_PROP_NAME] =
        g_param_spec_string("name", "Name",
                            "The alias name",
                            NULL,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    alias_properties[ALIAS_PROP_EXPANSION] =
        g_param_spec_string("expansion", "Expansion",
                            "The alias expansion text",
                            NULL,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, ALIAS_N_PROPERTIES,
                                      alias_properties);
}

static void
crsh_alias_exec_init(CrshAliasExec *self)
{
    self->name = NULL;
    self->expansion = NULL;
}

CrshAliasExec *
crsh_alias_exec_new(const gchar *name, const gchar *expansion)
{
    g_return_val_if_fail(name != NULL, NULL);
    g_return_val_if_fail(expansion != NULL, NULL);

    return g_object_new(CRSH_TYPE_ALIAS_EXEC,
                        "name", name,
                        "expansion", expansion,
                        NULL);
}

const gchar *
crsh_alias_exec_get_alias_name(CrshAliasExec *self)
{
    g_return_val_if_fail(CRSH_IS_ALIAS_EXEC(self), NULL);
    return self->name;
}

const gchar *
crsh_alias_exec_get_expansion(CrshAliasExec *self)
{
    g_return_val_if_fail(CRSH_IS_ALIAS_EXEC(self), NULL);
    return self->expansion;
}

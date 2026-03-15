/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-external-command.c - Wraps an external binary for execution */

#define CRSH_COMPILATION
#include "crsh-external-command.h"
#include "../interfaces/crsh-executable.h"
#include "../crsh-types.h"

#include <gio/gio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/**
 * SECTION:crsh-external-command
 * @title: CrshExternalCommand
 * @short_description: External binary wrapper
 *
 * #CrshExternalCommand wraps an external binary (e.g., /usr/bin/ls)
 * and implements the #CrshExecutable interface so it can be used in
 * pipelines and the shell's command dispatch.
 */

struct _CrshExternalCommand
{
    GObject  parent_instance;
    gchar   *path;
};

/* --- CrshExecutable interface --- */

static gint
crsh_external_command_execute(CrshExecutable  *executable,
                              gint             argc,
                              gchar          **argv,
                              GInputStream    *stdin_stream,
                              GOutputStream   *stdout_stream,
                              GOutputStream   *stderr_stream,
                              GError         **error)
{
    CrshExternalCommand *self;
    gchar **child_argv;
    gint exit_status = 0;
    gint i;
    GSpawnFlags flags;
    gboolean ok;

    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = CRSH_EXTERNAL_COMMAND(executable);

    /* Build argv with the full path as argv[0] */
    child_argv = g_new0(gchar *, argc + 1);
    child_argv[0] = g_strdup(self->path);
    for (i = 1; i < argc; i++) {
        child_argv[i] = g_strdup(argv[i]);
    }
    child_argv[argc] = NULL;

    flags = G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN;

    ok = g_spawn_sync(NULL,           /* working directory */
                      child_argv,
                      NULL,           /* envp (inherit) */
                      flags,
                      NULL, NULL,     /* child setup */
                      NULL, NULL,     /* stdout/stderr capture */
                      &exit_status,
                      error);

    g_strfreev(child_argv);

    if (!ok)
        return -1;

    if (WIFEXITED(exit_status))
        return WEXITSTATUS(exit_status);

    if (WIFSIGNALED(exit_status))
        return CRSH_EXIT_SIGNAL_BASE + WTERMSIG(exit_status);

    return exit_status;
}

static const gchar *
crsh_external_command_get_name(CrshExecutable *executable)
{
    CrshExternalCommand *self;
    const gchar *slash;

    self = CRSH_EXTERNAL_COMMAND(executable);

    slash = strrchr(self->path, '/');
    if (slash != NULL)
        return slash + 1;

    return self->path;
}

static const gchar *
crsh_external_command_get_description(CrshExecutable *executable)
{
    CrshExternalCommand *self;

    self = CRSH_EXTERNAL_COMMAND(executable);
    return self->path;
}

static gboolean
crsh_external_command_supports_pipe_input(CrshExecutable *executable)
{
    (void)executable;
    return TRUE;
}

static void
crsh_external_command_executable_iface_init(CrshExecutableInterface *iface)
{
    iface->execute             = crsh_external_command_execute;
    iface->get_name            = crsh_external_command_get_name;
    iface->get_description     = crsh_external_command_get_description;
    iface->supports_pipe_input = crsh_external_command_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_FINAL_TYPE_WITH_CODE(CrshExternalCommand, crsh_external_command,
    G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_EXECUTABLE,
                          crsh_external_command_executable_iface_init))

/* --- properties --- */

enum
{
    PROP_0,
    PROP_PATH,
    N_PROPERTIES
};

static GParamSpec *ext_properties[N_PROPERTIES] = { NULL, };

static void
crsh_external_command_get_property(GObject    *object,
                                   guint       prop_id,
                                   GValue     *value,
                                   GParamSpec *pspec)
{
    CrshExternalCommand *self;

    self = CRSH_EXTERNAL_COMMAND(object);

    switch (prop_id) {
    case PROP_PATH:
        g_value_set_string(value, self->path);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_external_command_set_property(GObject      *object,
                                   guint         prop_id,
                                   const GValue *value,
                                   GParamSpec   *pspec)
{
    CrshExternalCommand *self;

    self = CRSH_EXTERNAL_COMMAND(object);

    switch (prop_id) {
    case PROP_PATH:
        g_free(self->path);
        self->path = g_value_dup_string(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
crsh_external_command_finalize(GObject *object)
{
    CrshExternalCommand *self;

    self = CRSH_EXTERNAL_COMMAND(object);
    g_free(self->path);

    G_OBJECT_CLASS(crsh_external_command_parent_class)->finalize(object);
}

static void
crsh_external_command_class_init(CrshExternalCommandClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize     = crsh_external_command_finalize;
    object_class->get_property = crsh_external_command_get_property;
    object_class->set_property = crsh_external_command_set_property;

    ext_properties[PROP_PATH] =
        g_param_spec_string("path", "Path",
                            "Full path to the external binary",
                            NULL,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, N_PROPERTIES, ext_properties);
}

static void
crsh_external_command_init(CrshExternalCommand *self)
{
    self->path = NULL;
}

CrshExternalCommand *
crsh_external_command_new(const gchar *path)
{
    g_return_val_if_fail(path != NULL, NULL);

    return g_object_new(CRSH_TYPE_EXTERNAL_COMMAND,
                        "path", path,
                        NULL);
}

const gchar *
crsh_external_command_get_path(CrshExternalCommand *self)
{
    g_return_val_if_fail(CRSH_IS_EXTERNAL_COMMAND(self), NULL);
    return self->path;
}

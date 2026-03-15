/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-executable.c - CrshExecutable GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-executable.h"

/**
 * SECTION:crsh-executable
 * @title: CrshExecutable
 * @short_description: Interface for anything that can be executed
 *
 * #CrshExecutable is a GInterface that defines the fundamental contract
 * for anything the shell can run. All builtins, external commands,
 * shell functions, and aliases implement this interface.
 *
 * Each executable has a name, description, and declares whether it
 * supports piped stdin input. The execute() method carries out the
 * command with full control over argument passing and I/O streams.
 */

G_DEFINE_INTERFACE(CrshExecutable, crsh_executable, G_TYPE_OBJECT)

static void
crsh_executable_default_init(
    CrshExecutableInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gint
crsh_executable_execute(
    CrshExecutable  *self,
    gint             argc,
    gchar          **argv,
    GInputStream    *stdin_stream,
    GOutputStream   *stdout_stream,
    GOutputStream   *stderr_stream,
    GError         **error
){
    CrshExecutableInterface *iface;

    g_return_val_if_fail(CRSH_IS_EXECUTABLE(self), -1);
    g_return_val_if_fail(argc >= 0, -1);
    g_return_val_if_fail(error == NULL || *error == NULL, -1);

    iface = CRSH_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->execute != NULL, -1);

    return iface->execute(self, argc, argv, stdin_stream,
                          stdout_stream, stderr_stream, error);
}

const gchar *
crsh_executable_get_name(
    CrshExecutable *self
){
    CrshExecutableInterface *iface;

    g_return_val_if_fail(CRSH_IS_EXECUTABLE(self), NULL);

    iface = CRSH_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->get_name != NULL, NULL);

    return iface->get_name(self);
}

const gchar *
crsh_executable_get_description(
    CrshExecutable *self
){
    CrshExecutableInterface *iface;

    g_return_val_if_fail(CRSH_IS_EXECUTABLE(self), NULL);

    iface = CRSH_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->get_description != NULL, NULL);

    return iface->get_description(self);
}

gboolean
crsh_executable_supports_pipe_input(
    CrshExecutable *self
){
    CrshExecutableInterface *iface;

    g_return_val_if_fail(CRSH_IS_EXECUTABLE(self), FALSE);

    iface = CRSH_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->supports_pipe_input != NULL, FALSE);

    return iface->supports_pipe_input(self);
}

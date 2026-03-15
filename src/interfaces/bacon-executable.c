/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-executable.c - BaconExecutable GInterface implementation */

#define BACON_COMPILATION
#include "bacon-executable.h"

/**
 * SECTION:bacon-executable
 * @title: BaconExecutable
 * @short_description: Interface for anything that can be executed
 *
 * #BaconExecutable is a GInterface that defines the fundamental contract
 * for anything the shell can run. All builtins, external commands,
 * shell functions, and aliases implement this interface.
 *
 * Each executable has a name, description, and declares whether it
 * supports piped stdin input. The execute() method carries out the
 * command with full control over argument passing and I/O streams.
 */

G_DEFINE_INTERFACE(BaconExecutable, bacon_executable, G_TYPE_OBJECT)

static void
bacon_executable_default_init(
    BaconExecutableInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gint
bacon_executable_execute(
    BaconExecutable  *self,
    gint             argc,
    gchar          **argv,
    GInputStream    *stdin_stream,
    GOutputStream   *stdout_stream,
    GOutputStream   *stderr_stream,
    GError         **error
){
    BaconExecutableInterface *iface;

    g_return_val_if_fail(BACON_IS_EXECUTABLE(self), -1);
    g_return_val_if_fail(argc >= 0, -1);
    g_return_val_if_fail(error == NULL || *error == NULL, -1);

    iface = BACON_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->execute != NULL, -1);

    return iface->execute(self, argc, argv, stdin_stream,
                          stdout_stream, stderr_stream, error);
}

const gchar *
bacon_executable_get_name(
    BaconExecutable *self
){
    BaconExecutableInterface *iface;

    g_return_val_if_fail(BACON_IS_EXECUTABLE(self), NULL);

    iface = BACON_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->get_name != NULL, NULL);

    return iface->get_name(self);
}

const gchar *
bacon_executable_get_description(
    BaconExecutable *self
){
    BaconExecutableInterface *iface;

    g_return_val_if_fail(BACON_IS_EXECUTABLE(self), NULL);

    iface = BACON_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->get_description != NULL, NULL);

    return iface->get_description(self);
}

gboolean
bacon_executable_supports_pipe_input(
    BaconExecutable *self
){
    BaconExecutableInterface *iface;

    g_return_val_if_fail(BACON_IS_EXECUTABLE(self), FALSE);

    iface = BACON_EXECUTABLE_GET_IFACE(self);
    g_return_val_if_fail(iface->supports_pipe_input != NULL, FALSE);

    return iface->supports_pipe_input(self);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-executable.h - CrshExecutable GInterface */

#ifndef CRSH_EXECUTABLE_H
#define CRSH_EXECUTABLE_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <gio/gio.h>

G_BEGIN_DECLS

#define CRSH_TYPE_EXECUTABLE (crsh_executable_get_type())

G_DECLARE_INTERFACE(CrshExecutable, crsh_executable, CRSH, EXECUTABLE, GObject)

/**
 * CrshExecutableInterface:
 * @parent_iface: the parent interface
 * @execute: runs the executable with the given arguments and I/O streams
 * @get_name: returns the canonical name of this executable
 * @get_description: returns a human-readable description
 * @supports_pipe_input: returns whether this executable accepts piped stdin
 *
 * The virtual function table for the #CrshExecutable interface.
 * This is the fundamental "something that can be run" contract.
 * All shell builtins, external commands, functions, and aliases
 * implement this interface.
 */
struct _CrshExecutableInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gint          (*execute)              (CrshExecutable  *self,
                                           gint             argc,
                                           gchar          **argv,
                                           GInputStream    *stdin_stream,
                                           GOutputStream   *stdout_stream,
                                           GOutputStream   *stderr_stream,
                                           GError         **error);

    const gchar * (*get_name)             (CrshExecutable  *self);

    const gchar * (*get_description)      (CrshExecutable  *self);

    gboolean      (*supports_pipe_input)  (CrshExecutable  *self);
};

/**
 * crsh_executable_execute:
 * @self: a #CrshExecutable
 * @argc: number of arguments
 * @argv: (array length=argc): argument vector
 * @stdin_stream: (nullable): input stream, or %NULL
 * @stdout_stream: (nullable): output stream, or %NULL
 * @stderr_stream: (nullable): error stream, or %NULL
 * @error: return location for a #GError, or %NULL
 *
 * Runs the executable with the given arguments and I/O streams.
 * If a stream is %NULL the executable may use the default streams.
 *
 * Returns: the exit code (0 for success, non-zero for failure),
 *          or -1 on error with @error set
 */
gint crsh_executable_execute (CrshExecutable  *self,
                              gint             argc,
                              gchar          **argv,
                              GInputStream    *stdin_stream,
                              GOutputStream   *stdout_stream,
                              GOutputStream   *stderr_stream,
                              GError         **error);

/**
 * crsh_executable_get_name:
 * @self: a #CrshExecutable
 *
 * Returns the canonical name of this executable (e.g., "cd", "echo",
 * "/usr/bin/ls").
 *
 * Returns: (transfer none): the executable name
 */
const gchar *crsh_executable_get_name (CrshExecutable *self);

/**
 * crsh_executable_get_description:
 * @self: a #CrshExecutable
 *
 * Returns a short human-readable description of what this executable
 * does, suitable for help text or completion hints.
 *
 * Returns: (transfer none): the description string
 */
const gchar *crsh_executable_get_description (CrshExecutable *self);

/**
 * crsh_executable_supports_pipe_input:
 * @self: a #CrshExecutable
 *
 * Returns whether this executable can meaningfully consume data
 * from a piped stdin stream.
 *
 * Returns: %TRUE if the executable accepts piped input
 */
gboolean crsh_executable_supports_pipe_input (CrshExecutable *self);

G_END_DECLS

#endif /* CRSH_EXECUTABLE_H */

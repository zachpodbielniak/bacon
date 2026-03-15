/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-executable.h - BaconExecutable GInterface */

#ifndef BACON_EXECUTABLE_H
#define BACON_EXECUTABLE_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <gio/gio.h>

G_BEGIN_DECLS

#define BACON_TYPE_EXECUTABLE (bacon_executable_get_type())

G_DECLARE_INTERFACE(BaconExecutable, bacon_executable, BACON, EXECUTABLE, GObject)

/**
 * BaconExecutableInterface:
 * @parent_iface: the parent interface
 * @execute: runs the executable with the given arguments and I/O streams
 * @get_name: returns the canonical name of this executable
 * @get_description: returns a human-readable description
 * @supports_pipe_input: returns whether this executable accepts piped stdin
 *
 * The virtual function table for the #BaconExecutable interface.
 * This is the fundamental "something that can be run" contract.
 * All shell builtins, external commands, functions, and aliases
 * implement this interface.
 */
struct _BaconExecutableInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gint          (*execute)              (BaconExecutable  *self,
                                           gint             argc,
                                           gchar          **argv,
                                           GInputStream    *stdin_stream,
                                           GOutputStream   *stdout_stream,
                                           GOutputStream   *stderr_stream,
                                           GError         **error);

    const gchar * (*get_name)             (BaconExecutable  *self);

    const gchar * (*get_description)      (BaconExecutable  *self);

    gboolean      (*supports_pipe_input)  (BaconExecutable  *self);
};

/**
 * bacon_executable_execute:
 * @self: a #BaconExecutable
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
gint bacon_executable_execute (BaconExecutable  *self,
                              gint             argc,
                              gchar          **argv,
                              GInputStream    *stdin_stream,
                              GOutputStream   *stdout_stream,
                              GOutputStream   *stderr_stream,
                              GError         **error);

/**
 * bacon_executable_get_name:
 * @self: a #BaconExecutable
 *
 * Returns the canonical name of this executable (e.g., "cd", "echo",
 * "/usr/bin/ls").
 *
 * Returns: (transfer none): the executable name
 */
const gchar *bacon_executable_get_name (BaconExecutable *self);

/**
 * bacon_executable_get_description:
 * @self: a #BaconExecutable
 *
 * Returns a short human-readable description of what this executable
 * does, suitable for help text or completion hints.
 *
 * Returns: (transfer none): the description string
 */
const gchar *bacon_executable_get_description (BaconExecutable *self);

/**
 * bacon_executable_supports_pipe_input:
 * @self: a #BaconExecutable
 *
 * Returns whether this executable can meaningfully consume data
 * from a piped stdin stream.
 *
 * Returns: %TRUE if the executable accepts piped input
 */
gboolean bacon_executable_supports_pipe_input (BaconExecutable *self);

G_END_DECLS

#endif /* BACON_EXECUTABLE_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-io-context.h - I/O context for in-process commands */

#ifndef CRSH_IO_CONTEXT_H
#define CRSH_IO_CONTEXT_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <gio/gio.h>

G_BEGIN_DECLS

#define CRSH_TYPE_IO_CONTEXT (crsh_io_context_get_type())

G_DECLARE_FINAL_TYPE(CrshIoContext, crsh_io_context, CRSH, IO_CONTEXT, GObject)

/**
 * CrshIoContextForeachFunc:
 * @line: (transfer none): a single line of input (without trailing newline)
 * @user_data: user-supplied closure data
 *
 * Callback invoked for each line by crsh_io_context_foreach_line().
 *
 * Returns: %TRUE to continue iteration, %FALSE to stop
 */
typedef gboolean (*CrshIoContextForeachFunc) (const gchar *line,
                                               gpointer     user_data);

/**
 * crsh_io_context_new:
 * @in_stream: (nullable): the input stream, or %NULL
 * @out_stream: (nullable): the output stream, or %NULL
 * @err_stream: (nullable): the error stream, or %NULL
 *
 * Creates a new #CrshIoContext wrapping the given GIO streams.
 * The context takes a reference on each non-%NULL stream.
 *
 * Returns: (transfer full): a new #CrshIoContext
 */
CrshIoContext *crsh_io_context_new (GInputStream  *in_stream,
                                     GOutputStream *out_stream,
                                     GOutputStream *err_stream);

/**
 * crsh_io_context_read_line:
 * @self: a #CrshIoContext
 *
 * Reads a single line from the input stream.  The trailing newline
 * is stripped.
 *
 * Returns: (transfer full) (nullable): the line, or %NULL on EOF.
 *     Free with g_free().
 */
gchar *crsh_io_context_read_line (CrshIoContext *self);

/**
 * crsh_io_context_read_all:
 * @self: a #CrshIoContext
 *
 * Reads all remaining data from the input stream.
 *
 * Returns: (transfer full) (nullable): the data as a string, or
 *     %NULL on error.  Free with g_free().
 */
gchar *crsh_io_context_read_all (CrshIoContext *self);

/**
 * crsh_io_context_write:
 * @self: a #CrshIoContext
 * @data: the data to write
 * @len: length of @data in bytes, or -1 if NUL-terminated
 *
 * Writes @data to the output stream.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean crsh_io_context_write (CrshIoContext *self,
                                 const gchar   *data,
                                 gssize         len);

/**
 * crsh_io_context_printf:
 * @self: a #CrshIoContext
 * @format: a printf-style format string
 * @...: format arguments
 *
 * Writes a formatted string to the output stream.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean crsh_io_context_printf (CrshIoContext *self,
                                  const gchar   *format,
                                  ...) G_GNUC_PRINTF(2, 3);

/**
 * crsh_io_context_foreach_line:
 * @self: a #CrshIoContext
 * @callback: (scope call): function to call for each line
 * @user_data: (closure): data to pass to @callback
 *
 * Reads lines from the input stream, invoking @callback for each
 * line until EOF or @callback returns %FALSE.
 */
void crsh_io_context_foreach_line (CrshIoContext            *self,
                                    CrshIoContextForeachFunc  callback,
                                    gpointer                  user_data);

/**
 * crsh_io_context_get_input_stream:
 * @self: a #CrshIoContext
 *
 * Returns the underlying input stream.
 *
 * Returns: (transfer none) (nullable): the #GInputStream
 */
GInputStream *crsh_io_context_get_input_stream (CrshIoContext *self);

/**
 * crsh_io_context_get_output_stream:
 * @self: a #CrshIoContext
 *
 * Returns the underlying output stream.
 *
 * Returns: (transfer none) (nullable): the #GOutputStream
 */
GOutputStream *crsh_io_context_get_output_stream (CrshIoContext *self);

/**
 * crsh_io_context_get_error_stream:
 * @self: a #CrshIoContext
 *
 * Returns the underlying error stream.
 *
 * Returns: (transfer none) (nullable): the #GOutputStream
 */
GOutputStream *crsh_io_context_get_error_stream (CrshIoContext *self);

G_END_DECLS

#endif /* CRSH_IO_CONTEXT_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-io-context.h - I/O context for in-process commands */

#ifndef BACON_IO_CONTEXT_H
#define BACON_IO_CONTEXT_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <gio/gio.h>

G_BEGIN_DECLS

#define BACON_TYPE_IO_CONTEXT (bacon_io_context_get_type())

G_DECLARE_FINAL_TYPE(BaconIoContext, bacon_io_context, BACON, IO_CONTEXT, GObject)

/**
 * BaconIoContextForeachFunc:
 * @line: (transfer none): a single line of input (without trailing newline)
 * @user_data: user-supplied closure data
 *
 * Callback invoked for each line by bacon_io_context_foreach_line().
 *
 * Returns: %TRUE to continue iteration, %FALSE to stop
 */
typedef gboolean (*BaconIoContextForeachFunc) (const gchar *line,
                                               gpointer     user_data);

/**
 * bacon_io_context_new:
 * @in_stream: (nullable): the input stream, or %NULL
 * @out_stream: (nullable): the output stream, or %NULL
 * @err_stream: (nullable): the error stream, or %NULL
 *
 * Creates a new #BaconIoContext wrapping the given GIO streams.
 * The context takes a reference on each non-%NULL stream.
 *
 * Returns: (transfer full): a new #BaconIoContext
 */
BaconIoContext *bacon_io_context_new (GInputStream  *in_stream,
                                     GOutputStream *out_stream,
                                     GOutputStream *err_stream);

/**
 * bacon_io_context_read_line:
 * @self: a #BaconIoContext
 *
 * Reads a single line from the input stream.  The trailing newline
 * is stripped.
 *
 * Returns: (transfer full) (nullable): the line, or %NULL on EOF.
 *     Free with g_free().
 */
gchar *bacon_io_context_read_line (BaconIoContext *self);

/**
 * bacon_io_context_read_all:
 * @self: a #BaconIoContext
 *
 * Reads all remaining data from the input stream.
 *
 * Returns: (transfer full) (nullable): the data as a string, or
 *     %NULL on error.  Free with g_free().
 */
gchar *bacon_io_context_read_all (BaconIoContext *self);

/**
 * bacon_io_context_write:
 * @self: a #BaconIoContext
 * @data: the data to write
 * @len: length of @data in bytes, or -1 if NUL-terminated
 *
 * Writes @data to the output stream.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean bacon_io_context_write (BaconIoContext *self,
                                 const gchar   *data,
                                 gssize         len);

/**
 * bacon_io_context_printf:
 * @self: a #BaconIoContext
 * @format: a printf-style format string
 * @...: format arguments
 *
 * Writes a formatted string to the output stream.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean bacon_io_context_printf (BaconIoContext *self,
                                  const gchar   *format,
                                  ...) G_GNUC_PRINTF(2, 3);

/**
 * bacon_io_context_foreach_line:
 * @self: a #BaconIoContext
 * @callback: (scope call): function to call for each line
 * @user_data: (closure): data to pass to @callback
 *
 * Reads lines from the input stream, invoking @callback for each
 * line until EOF or @callback returns %FALSE.
 */
void bacon_io_context_foreach_line (BaconIoContext            *self,
                                    BaconIoContextForeachFunc  callback,
                                    gpointer                  user_data);

/**
 * bacon_io_context_get_input_stream:
 * @self: a #BaconIoContext
 *
 * Returns the underlying input stream.
 *
 * Returns: (transfer none) (nullable): the #GInputStream
 */
GInputStream *bacon_io_context_get_input_stream (BaconIoContext *self);

/**
 * bacon_io_context_get_output_stream:
 * @self: a #BaconIoContext
 *
 * Returns the underlying output stream.
 *
 * Returns: (transfer none) (nullable): the #GOutputStream
 */
GOutputStream *bacon_io_context_get_output_stream (BaconIoContext *self);

/**
 * bacon_io_context_get_error_stream:
 * @self: a #BaconIoContext
 *
 * Returns the underlying error stream.
 *
 * Returns: (transfer none) (nullable): the #GOutputStream
 */
GOutputStream *bacon_io_context_get_error_stream (BaconIoContext *self);

G_END_DECLS

#endif /* BACON_IO_CONTEXT_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-output-filter.h - CrshOutputFilter GInterface */

#ifndef CRSH_OUTPUT_FILTER_H
#define CRSH_OUTPUT_FILTER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_OUTPUT_FILTER (crsh_output_filter_get_type())

G_DECLARE_INTERFACE(CrshOutputFilter, crsh_output_filter, CRSH, OUTPUT_FILTER, GObject)

/**
 * CrshOutputFilterInterface:
 * @parent_iface: the parent interface
 * @filter_output: transforms command output text before display
 *
 * The virtual function table for the #CrshOutputFilter interface.
 * Output filters process command output before it is written to the
 * terminal, enabling features like syntax highlighting, paging,
 * or output reformatting.
 */
struct _CrshOutputFilterInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*filter_output) (CrshOutputFilter *self,
                              const gchar      *text,
                              gsize             len,
                              gsize            *out_len);
};

/**
 * crsh_output_filter_filter_output:
 * @self: a #CrshOutputFilter
 * @text: the raw output text
 * @len: length of @text in bytes, or 0 if NUL-terminated
 * @out_len: (out) (optional): return location for the length of the
 *           filtered output, or %NULL
 *
 * Transforms command output text before it is displayed to the user.
 * The returned string may contain ANSI escape sequences for coloring
 * or other terminal formatting.
 *
 * Returns: (transfer full): the filtered text, free with g_free()
 */
gchar *crsh_output_filter_filter_output (CrshOutputFilter *self,
                                         const gchar      *text,
                                         gsize             len,
                                         gsize            *out_len);

G_END_DECLS

#endif /* CRSH_OUTPUT_FILTER_H */

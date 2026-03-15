/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-output-filter.h - BaconOutputFilter GInterface */

#ifndef BACON_OUTPUT_FILTER_H
#define BACON_OUTPUT_FILTER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_OUTPUT_FILTER (bacon_output_filter_get_type())

G_DECLARE_INTERFACE(BaconOutputFilter, bacon_output_filter, BACON, OUTPUT_FILTER, GObject)

/**
 * BaconOutputFilterInterface:
 * @parent_iface: the parent interface
 * @filter_output: transforms command output text before display
 *
 * The virtual function table for the #BaconOutputFilter interface.
 * Output filters process command output before it is written to the
 * terminal, enabling features like syntax highlighting, paging,
 * or output reformatting.
 */
struct _BaconOutputFilterInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*filter_output) (BaconOutputFilter *self,
                              const gchar      *text,
                              gsize             len,
                              gsize            *out_len);
};

/**
 * bacon_output_filter_filter_output:
 * @self: a #BaconOutputFilter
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
gchar *bacon_output_filter_filter_output (BaconOutputFilter *self,
                                         const gchar      *text,
                                         gsize             len,
                                         gsize            *out_len);

G_END_DECLS

#endif /* BACON_OUTPUT_FILTER_H */

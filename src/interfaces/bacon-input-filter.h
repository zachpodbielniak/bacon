/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-input-filter.h - BaconInputFilter GInterface */

#ifndef BACON_INPUT_FILTER_H
#define BACON_INPUT_FILTER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_INPUT_FILTER (bacon_input_filter_get_type())

G_DECLARE_INTERFACE(BaconInputFilter, bacon_input_filter, BACON, INPUT_FILTER, GObject)

/**
 * BaconInputFilterInterface:
 * @parent_iface: the parent interface
 * @filter_input: transforms raw input text before parsing
 *
 * The virtual function table for the #BaconInputFilter interface.
 * Input filters process raw command-line text before it reaches the
 * parser, enabling features like alias expansion, history expansion,
 * or custom syntax transformations.
 */
struct _BaconInputFilterInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*filter_input) (BaconInputFilter *self,
                             const gchar     *text,
                             gsize            len,
                             gsize           *out_len);
};

/**
 * bacon_input_filter_filter_input:
 * @self: a #BaconInputFilter
 * @text: the raw input text
 * @len: length of @text in bytes, or 0 if NUL-terminated
 * @out_len: (out) (optional): return location for the length of the
 *           filtered output, or %NULL
 *
 * Transforms raw input text before it reaches the shell parser.
 * The returned string may be the same as @text (copied), a modified
 * version, or a completely different string.
 *
 * Returns: (transfer full): the filtered text, free with g_free()
 */
gchar *bacon_input_filter_filter_input (BaconInputFilter *self,
                                       const gchar     *text,
                                       gsize            len,
                                       gsize           *out_len);

G_END_DECLS

#endif /* BACON_INPUT_FILTER_H */

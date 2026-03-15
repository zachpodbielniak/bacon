/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-input-filter.h - CrshInputFilter GInterface */

#ifndef CRSH_INPUT_FILTER_H
#define CRSH_INPUT_FILTER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_INPUT_FILTER (crsh_input_filter_get_type())

G_DECLARE_INTERFACE(CrshInputFilter, crsh_input_filter, CRSH, INPUT_FILTER, GObject)

/**
 * CrshInputFilterInterface:
 * @parent_iface: the parent interface
 * @filter_input: transforms raw input text before parsing
 *
 * The virtual function table for the #CrshInputFilter interface.
 * Input filters process raw command-line text before it reaches the
 * parser, enabling features like alias expansion, history expansion,
 * or custom syntax transformations.
 */
struct _CrshInputFilterInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*filter_input) (CrshInputFilter *self,
                             const gchar     *text,
                             gsize            len,
                             gsize           *out_len);
};

/**
 * crsh_input_filter_filter_input:
 * @self: a #CrshInputFilter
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
gchar *crsh_input_filter_filter_input (CrshInputFilter *self,
                                       const gchar     *text,
                                       gsize            len,
                                       gsize           *out_len);

G_END_DECLS

#endif /* CRSH_INPUT_FILTER_H */

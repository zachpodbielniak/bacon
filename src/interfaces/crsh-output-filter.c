/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-output-filter.c - CrshOutputFilter GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-output-filter.h"

/**
 * SECTION:crsh-output-filter
 * @title: CrshOutputFilter
 * @short_description: Interface for post-execution output transformation
 *
 * #CrshOutputFilter is a GInterface for transforming command output
 * before it reaches the terminal. Implementations can add syntax
 * highlighting, reformat tables, filter lines, or apply any other
 * text transformation to command output.
 *
 * Multiple output filters may be chained together in a pipeline,
 * with each filter receiving the output of the previous one.
 */

G_DEFINE_INTERFACE(CrshOutputFilter, crsh_output_filter, G_TYPE_OBJECT)

static void
crsh_output_filter_default_init(
    CrshOutputFilterInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gchar *
crsh_output_filter_filter_output(
    CrshOutputFilter *self,
    const gchar      *text,
    gsize             len,
    gsize            *out_len
){
    CrshOutputFilterInterface *iface;

    g_return_val_if_fail(CRSH_IS_OUTPUT_FILTER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    iface = CRSH_OUTPUT_FILTER_GET_IFACE(self);
    g_return_val_if_fail(iface->filter_output != NULL, NULL);

    return iface->filter_output(self, text, len, out_len);
}

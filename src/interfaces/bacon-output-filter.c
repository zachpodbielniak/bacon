/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-output-filter.c - BaconOutputFilter GInterface implementation */

#define BACON_COMPILATION
#include "bacon-output-filter.h"

/**
 * SECTION:bacon-output-filter
 * @title: BaconOutputFilter
 * @short_description: Interface for post-execution output transformation
 *
 * #BaconOutputFilter is a GInterface for transforming command output
 * before it reaches the terminal. Implementations can add syntax
 * highlighting, reformat tables, filter lines, or apply any other
 * text transformation to command output.
 *
 * Multiple output filters may be chained together in a pipeline,
 * with each filter receiving the output of the previous one.
 */

G_DEFINE_INTERFACE(BaconOutputFilter, bacon_output_filter, G_TYPE_OBJECT)

static void
bacon_output_filter_default_init(
    BaconOutputFilterInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gchar *
bacon_output_filter_filter_output(
    BaconOutputFilter *self,
    const gchar      *text,
    gsize             len,
    gsize            *out_len
){
    BaconOutputFilterInterface *iface;

    g_return_val_if_fail(BACON_IS_OUTPUT_FILTER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    iface = BACON_OUTPUT_FILTER_GET_IFACE(self);
    g_return_val_if_fail(iface->filter_output != NULL, NULL);

    return iface->filter_output(self, text, len, out_len);
}

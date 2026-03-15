/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-input-filter.c - BaconInputFilter GInterface implementation */

#define BACON_COMPILATION
#include "bacon-input-filter.h"

/**
 * SECTION:bacon-input-filter
 * @title: BaconInputFilter
 * @short_description: Interface for pre-parse input transformation
 *
 * #BaconInputFilter is a GInterface for transforming raw command-line
 * text before it reaches the shell parser. Implementations can perform
 * alias expansion, history substitution, brace expansion, or any
 * other text-level transformation on user input.
 *
 * Multiple input filters may be chained together in a pipeline,
 * with each filter receiving the output of the previous one.
 */

G_DEFINE_INTERFACE(BaconInputFilter, bacon_input_filter, G_TYPE_OBJECT)

static void
bacon_input_filter_default_init(
    BaconInputFilterInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gchar *
bacon_input_filter_filter_input(
    BaconInputFilter *self,
    const gchar     *text,
    gsize            len,
    gsize           *out_len
){
    BaconInputFilterInterface *iface;

    g_return_val_if_fail(BACON_IS_INPUT_FILTER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    iface = BACON_INPUT_FILTER_GET_IFACE(self);
    g_return_val_if_fail(iface->filter_input != NULL, NULL);

    return iface->filter_input(self, text, len, out_len);
}

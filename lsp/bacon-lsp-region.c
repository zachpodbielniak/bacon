/*
 * bacon-lsp-region.c - Language region in a bacon document
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-region.h"

G_DEFINE_BOXED_TYPE(BaconLspRegion, bacon_lsp_region,
                    bacon_lsp_region_copy, bacon_lsp_region_free)

BaconLspRegion *
bacon_lsp_region_new(BaconLspLanguage  language,
                     guint             start_line,
                     guint             start_col,
                     guint             end_line,
                     guint             end_col,
                     const gchar      *text,
                     guint             group_index)
{
    BaconLspRegion *r;

    r = g_new0(BaconLspRegion, 1);
    r->language = language;
    r->start_line = start_line;
    r->start_col = start_col;
    r->end_line = end_line;
    r->end_col = end_col;
    r->text = g_strdup(text);
    r->group_index = group_index;
    return r;
}

BaconLspRegion *
bacon_lsp_region_copy(const BaconLspRegion *region)
{
    if (region == NULL)
        return NULL;
    return bacon_lsp_region_new(region->language,
                                region->start_line, region->start_col,
                                region->end_line, region->end_col,
                                region->text, region->group_index);
}

void
bacon_lsp_region_free(BaconLspRegion *region)
{
    if (region == NULL)
        return;
    g_free(region->text);
    g_free(region);
}

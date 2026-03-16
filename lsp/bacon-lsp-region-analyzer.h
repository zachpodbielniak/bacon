/*
 * bacon-lsp-region-analyzer.h - C/shell region analysis for bacon documents
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_REGION_ANALYZER_H
#define BACON_LSP_REGION_ANALYZER_H

#include <glib.h>
#include "bacon-lsp-region.h"

G_BEGIN_DECLS

/*
 * bacon_lsp_analyze_regions:
 * @text: the full text of a bacon .strip document
 *
 * Analyzes the document line-by-line using bacon's C/shell discrimination
 * heuristics, producing an ordered list of BaconLspRegion.
 *
 * Returns: (transfer full) (element-type BaconLspRegion): a GSList of
 *     BaconLspRegion. Free with g_slist_free_full(list, bacon_lsp_region_free).
 */
GSList *bacon_lsp_analyze_regions (const gchar *text);

G_END_DECLS

#endif /* BACON_LSP_REGION_ANALYZER_H */

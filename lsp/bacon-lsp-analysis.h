/*
 * bacon-lsp-analysis.h - Bacon-specific LSP analysis
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_ANALYSIS_H
#define BACON_LSP_ANALYSIS_H

#include <glib.h>
#include <json-glib/json-glib.h>
#include "bacon-lsp-document.h"

G_BEGIN_DECLS

/* Completion for bacon builtins and shell/C keywords */
JsonNode *bacon_lsp_complete        (BaconLspDocument *doc,
                                     guint             line,
                                     guint             col);

/* Hover info for builtins and keywords */
JsonNode *bacon_lsp_hover           (BaconLspDocument *doc,
                                     guint             line,
                                     guint             col);

/* Document symbols (functions, aliases, struct definitions) */
JsonNode *bacon_lsp_document_symbols(BaconLspDocument *doc);

/* Semantic tokens for the full document */
JsonNode *bacon_lsp_semantic_tokens (BaconLspDocument *doc);

G_END_DECLS

#endif /* BACON_LSP_ANALYSIS_H */

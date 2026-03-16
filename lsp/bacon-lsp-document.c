/*
 * bacon-lsp-document.c - Document management for bacon LSP
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-document.h"
#include "bacon-lsp-region-analyzer.h"

/* Forward declaration for region analysis */

BaconLspDocument *
bacon_lsp_document_new(const gchar *uri,
                       const gchar *text,
                       gint         version)
{
    BaconLspDocument *doc;

    doc = g_new0(BaconLspDocument, 1);
    doc->uri = g_strdup(uri);
    doc->text = g_strdup(text);
    doc->version = version;
    doc->regions = bacon_lsp_analyze_regions(text);
    doc->diagnostics = NULL;
    return doc;
}

void
bacon_lsp_document_update(BaconLspDocument *doc,
                          const gchar      *text,
                          gint              version)
{
    g_return_if_fail(doc != NULL);

    g_free(doc->text);
    doc->text = g_strdup(text);
    doc->version = version;

    /* Re-analyze regions */
    g_slist_free_full(doc->regions, (GDestroyNotify)bacon_lsp_region_free);
    doc->regions = bacon_lsp_analyze_regions(text);

    /* Clear old diagnostics */
    g_slist_free_full(doc->diagnostics, (GDestroyNotify)bacon_lsp_diagnostic_free);
    doc->diagnostics = NULL;
}

void
bacon_lsp_document_free(BaconLspDocument *doc)
{
    if (doc == NULL)
        return;
    g_free(doc->uri);
    g_free(doc->text);
    g_slist_free_full(doc->regions, (GDestroyNotify)bacon_lsp_region_free);
    g_slist_free_full(doc->diagnostics, (GDestroyNotify)bacon_lsp_diagnostic_free);
    g_free(doc);
}

BaconLspRegion *
bacon_lsp_document_region_at(BaconLspDocument *doc,
                             guint             line,
                             guint             col)
{
    GSList *l;

    g_return_val_if_fail(doc != NULL, NULL);

    for (l = doc->regions; l != NULL; l = l->next) {
        BaconLspRegion *r = l->data;

        if (line >= r->start_line && line <= r->end_line) {
            /* Single-line region: check columns */
            if (r->start_line == r->end_line) {
                if (col >= r->start_col && col <= r->end_col)
                    return r;
            } else if (line == r->start_line) {
                if (col >= r->start_col)
                    return r;
            } else if (line == r->end_line) {
                if (col <= r->end_col)
                    return r;
            } else {
                return r;  /* line is strictly between start and end */
            }
        }
    }
    return NULL;
}

GHashTable *
bacon_lsp_document_store_new(void)
{
    return g_hash_table_new_full(g_str_hash, g_str_equal,
                                 NULL,
                                 (GDestroyNotify)bacon_lsp_document_free);
}

BaconLspDocument *
bacon_lsp_document_store_open(GHashTable  *store,
                              const gchar *uri,
                              const gchar *text,
                              gint         version)
{
    BaconLspDocument *doc;

    doc = bacon_lsp_document_new(uri, text, version);
    g_hash_table_replace(store, doc->uri, doc);
    return doc;
}

BaconLspDocument *
bacon_lsp_document_store_get(GHashTable  *store,
                             const gchar *uri)
{
    return g_hash_table_lookup(store, uri);
}

void
bacon_lsp_document_store_close(GHashTable  *store,
                               const gchar *uri)
{
    g_hash_table_remove(store, uri);
}

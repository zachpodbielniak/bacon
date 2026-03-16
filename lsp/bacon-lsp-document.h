/*
 * bacon-lsp-document.h - Document management for bacon LSP
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_DOCUMENT_H
#define BACON_LSP_DOCUMENT_H

#include <glib.h>
#include "bacon-lsp-region.h"
#include "bacon-lsp-diagnostic.h"

G_BEGIN_DECLS

typedef struct _BaconLspDocument
{
    gchar  *uri;
    gchar  *text;
    gint    version;
    GSList *regions;       /* GSList of BaconLspRegion* */
    GSList *diagnostics;   /* GSList of BaconLspDiagnostic* */
} BaconLspDocument;

/* Document lifecycle */
BaconLspDocument *bacon_lsp_document_new   (const gchar *uri,
                                            const gchar *text,
                                            gint         version);
void              bacon_lsp_document_update(BaconLspDocument *doc,
                                            const gchar      *text,
                                            gint              version);
void              bacon_lsp_document_free  (BaconLspDocument *doc);

/* Region query */
BaconLspRegion   *bacon_lsp_document_region_at(BaconLspDocument *doc,
                                               guint             line,
                                               guint             col);

/* Document store (GHashTable wrapper) */
GHashTable       *bacon_lsp_document_store_new  (void);
BaconLspDocument *bacon_lsp_document_store_open (GHashTable  *store,
                                                 const gchar *uri,
                                                 const gchar *text,
                                                 gint         version);
BaconLspDocument *bacon_lsp_document_store_get  (GHashTable  *store,
                                                 const gchar *uri);
void              bacon_lsp_document_store_close(GHashTable  *store,
                                                 const gchar *uri);

G_END_DECLS

#endif /* BACON_LSP_DOCUMENT_H */

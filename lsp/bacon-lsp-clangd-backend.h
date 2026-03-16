/*
 * bacon-lsp-clangd-backend.h - clangd integration backend
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_CLANGD_BACKEND_H
#define BACON_LSP_CLANGD_BACKEND_H

#include <glib-object.h>
#include "bacon-lsp-backend.h"
#include "bacon-lsp-region.h"

G_BEGIN_DECLS

#define BACON_TYPE_LSP_CLANGD_BACKEND (bacon_lsp_clangd_backend_get_type())

G_DECLARE_FINAL_TYPE(BaconLspClangdBackend, bacon_lsp_clangd_backend,
                     BACON, LSP_CLANGD_BACKEND, GObject)

BaconLspClangdBackend *bacon_lsp_clangd_backend_new (void);

/* Sync a virtual C document derived from analyzed regions */
void bacon_lsp_clangd_backend_sync_regions (BaconLspClangdBackend *self,
                                            const gchar           *uri,
                                            GSList                *c_regions,
                                            gint                   version);

/* Translate position from .strip file to virtual C file */
gboolean bacon_lsp_clangd_backend_translate_to_virtual (BaconLspClangdBackend *self,
                                                         const gchar           *uri,
                                                         guint                  strip_line,
                                                         guint                  strip_col,
                                                         guint                 *virt_line,
                                                         guint                 *virt_col);

/* Translate position from virtual C file back to .strip file */
gboolean bacon_lsp_clangd_backend_translate_from_virtual (BaconLspClangdBackend *self,
                                                           const gchar           *uri,
                                                           guint                  virt_line,
                                                           guint                  virt_col,
                                                           guint                 *strip_line,
                                                           guint                 *strip_col);

G_END_DECLS

#endif /* BACON_LSP_CLANGD_BACKEND_H */

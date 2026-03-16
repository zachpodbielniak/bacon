/*
 * bacon-lsp-bash-backend.h - bash-language-server integration backend
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_BASH_BACKEND_H
#define BACON_LSP_BASH_BACKEND_H

#include <glib-object.h>
#include "bacon-lsp-backend.h"
#include "bacon-lsp-region.h"

G_BEGIN_DECLS

#define BACON_TYPE_LSP_BASH_BACKEND (bacon_lsp_bash_backend_get_type())

G_DECLARE_FINAL_TYPE(BaconLspBashBackend, bacon_lsp_bash_backend,
                     BACON, LSP_BASH_BACKEND, GObject)

BaconLspBashBackend *bacon_lsp_bash_backend_new (void);

/* Sync shell regions for a document */
void bacon_lsp_bash_backend_sync_regions (BaconLspBashBackend *self,
                                          const gchar         *uri,
                                          GSList              *shell_regions,
                                          gint                 version);

G_END_DECLS

#endif /* BACON_LSP_BASH_BACKEND_H */

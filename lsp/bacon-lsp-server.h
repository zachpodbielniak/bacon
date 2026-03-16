/*
 * bacon-lsp-server.h - Main LSP server
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_SERVER_H
#define BACON_LSP_SERVER_H

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_LSP_SERVER (bacon_lsp_server_get_type())

G_DECLARE_FINAL_TYPE(BaconLspServer, bacon_lsp_server, BACON, LSP_SERVER, GObject)

BaconLspServer *bacon_lsp_server_new (void);
gint            bacon_lsp_server_run (BaconLspServer *self);

G_END_DECLS

#endif /* BACON_LSP_SERVER_H */

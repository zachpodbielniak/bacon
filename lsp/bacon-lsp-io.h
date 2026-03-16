/*
 * bacon-lsp-io.h - LSP JSON-RPC transport
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_IO_H
#define BACON_LSP_IO_H

#include <glib.h>
#include <json-glib/json-glib.h>

G_BEGIN_DECLS

gchar    *bacon_lsp_read_message       (GError     **error);
void      bacon_lsp_write_message      (const gchar *json_str);
void      bacon_lsp_send_response      (gint64       id,
                                        JsonNode    *result);
void      bacon_lsp_send_error         (gint64       id,
                                        gint         code,
                                        const gchar *message);
void      bacon_lsp_send_notification  (const gchar *method,
                                        JsonNode    *params);

G_END_DECLS

#endif /* BACON_LSP_IO_H */

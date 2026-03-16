/*
 * bacon-lsp-backend.h - Language backend interface
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_BACKEND_H
#define BACON_LSP_BACKEND_H

#include <glib-object.h>
#include <json-glib/json-glib.h>

G_BEGIN_DECLS

#define BACON_TYPE_LSP_BACKEND (bacon_lsp_backend_get_type())

G_DECLARE_INTERFACE(BaconLspBackend, bacon_lsp_backend, BACON, LSP_BACKEND, GObject)

struct _BaconLspBackendInterface
{
    GTypeInterface  parent_iface;

    /* Start the backend subprocess */
    gboolean  (*start)       (BaconLspBackend  *self,
                              const gchar      *workspace_root,
                              GError          **error);

    /* Stop the backend */
    void      (*stop)        (BaconLspBackend  *self);

    /* Sync document content (didOpen/didChange equivalent) */
    void      (*sync)        (BaconLspBackend  *self,
                              const gchar      *uri,
                              const gchar      *text,
                              gint              version);

    /* Close document */
    void      (*close)       (BaconLspBackend  *self,
                              const gchar      *uri);

    /* textDocument/completion */
    JsonNode *(*completion)  (BaconLspBackend  *self,
                              const gchar      *uri,
                              guint             line,
                              guint             col);

    /* textDocument/hover */
    JsonNode *(*hover)       (BaconLspBackend  *self,
                              const gchar      *uri,
                              guint             line,
                              guint             col);

    /* textDocument/definition */
    JsonNode *(*definition)  (BaconLspBackend  *self,
                              const gchar      *uri,
                              guint             line,
                              guint             col);
};

/* Public methods that dispatch to the interface vtable */
gboolean   bacon_lsp_backend_start      (BaconLspBackend  *self,
                                          const gchar      *workspace_root,
                                          GError          **error);
void       bacon_lsp_backend_stop       (BaconLspBackend  *self);
void       bacon_lsp_backend_sync       (BaconLspBackend  *self,
                                          const gchar      *uri,
                                          const gchar      *text,
                                          gint              version);
void       bacon_lsp_backend_close      (BaconLspBackend  *self,
                                          const gchar      *uri);
JsonNode  *bacon_lsp_backend_completion (BaconLspBackend  *self,
                                          const gchar      *uri,
                                          guint             line,
                                          guint             col);
JsonNode  *bacon_lsp_backend_hover      (BaconLspBackend  *self,
                                          const gchar      *uri,
                                          guint             line,
                                          guint             col);
JsonNode  *bacon_lsp_backend_definition (BaconLspBackend  *self,
                                          const gchar      *uri,
                                          guint             line,
                                          guint             col);

G_END_DECLS

#endif /* BACON_LSP_BACKEND_H */

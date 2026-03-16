/*
 * bacon-lsp-backend.c - Language backend interface
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-backend.h"

G_DEFINE_INTERFACE(BaconLspBackend, bacon_lsp_backend, G_TYPE_OBJECT)

static void
bacon_lsp_backend_default_init(
    BaconLspBackendInterface *iface
)
{
    (void)iface;
}

gboolean
bacon_lsp_backend_start(
    BaconLspBackend  *self,
    const gchar      *workspace_root,
    GError          **error
)
{
    BaconLspBackendInterface *iface;

    g_return_val_if_fail(BACON_IS_LSP_BACKEND(self), FALSE);

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->start != NULL)
        return iface->start(self, workspace_root, error);
    return TRUE;
}

void
bacon_lsp_backend_stop(
    BaconLspBackend *self
)
{
    BaconLspBackendInterface *iface;

    g_return_if_fail(BACON_IS_LSP_BACKEND(self));

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->stop != NULL)
        iface->stop(self);
}

void
bacon_lsp_backend_sync(
    BaconLspBackend *self,
    const gchar     *uri,
    const gchar     *text,
    gint             version
)
{
    BaconLspBackendInterface *iface;

    g_return_if_fail(BACON_IS_LSP_BACKEND(self));

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->sync != NULL)
        iface->sync(self, uri, text, version);
}

void
bacon_lsp_backend_close(
    BaconLspBackend *self,
    const gchar     *uri
)
{
    BaconLspBackendInterface *iface;

    g_return_if_fail(BACON_IS_LSP_BACKEND(self));

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->close != NULL)
        iface->close(self, uri);
}

JsonNode *
bacon_lsp_backend_completion(
    BaconLspBackend *self,
    const gchar     *uri,
    guint            line,
    guint            col
)
{
    BaconLspBackendInterface *iface;

    g_return_val_if_fail(BACON_IS_LSP_BACKEND(self), NULL);

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->completion != NULL)
        return iface->completion(self, uri, line, col);
    return NULL;
}

JsonNode *
bacon_lsp_backend_hover(
    BaconLspBackend *self,
    const gchar     *uri,
    guint            line,
    guint            col
)
{
    BaconLspBackendInterface *iface;

    g_return_val_if_fail(BACON_IS_LSP_BACKEND(self), NULL);

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->hover != NULL)
        return iface->hover(self, uri, line, col);
    return NULL;
}

JsonNode *
bacon_lsp_backend_definition(
    BaconLspBackend *self,
    const gchar     *uri,
    guint            line,
    guint            col
)
{
    BaconLspBackendInterface *iface;

    g_return_val_if_fail(BACON_IS_LSP_BACKEND(self), NULL);

    iface = BACON_LSP_BACKEND_GET_IFACE(self);
    if (iface->definition != NULL)
        return iface->definition(self, uri, line, col);
    return NULL;
}

/*
 * bacon-lsp-diagnostic.h - LSP diagnostic boxed type
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_DIAGNOSTIC_H
#define BACON_LSP_DIAGNOSTIC_H

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_LSP_DIAGNOSTIC (bacon_lsp_diagnostic_get_type())

GType bacon_lsp_diagnostic_get_type (void) G_GNUC_CONST;

typedef struct _BaconLspDiagnostic
{
    guint   start_line;
    guint   start_col;
    guint   end_line;
    guint   end_col;
    gint    severity;   /* 1=error, 2=warning, 3=info, 4=hint */
    gchar  *message;
    gchar  *code;
    gchar  *source;     /* "bacon", "clangd", or "bash-language-server" */
} BaconLspDiagnostic;

BaconLspDiagnostic *bacon_lsp_diagnostic_new  (guint        start_line,
                                                guint        start_col,
                                                guint        end_line,
                                                guint        end_col,
                                                gint         severity,
                                                const gchar *message,
                                                const gchar *code,
                                                const gchar *source);
BaconLspDiagnostic *bacon_lsp_diagnostic_copy (const BaconLspDiagnostic *diag);
void                bacon_lsp_diagnostic_free (BaconLspDiagnostic *diag);

G_END_DECLS

#endif /* BACON_LSP_DIAGNOSTIC_H */

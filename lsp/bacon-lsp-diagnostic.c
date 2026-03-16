/*
 * bacon-lsp-diagnostic.c - LSP diagnostic boxed type
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-diagnostic.h"

G_DEFINE_BOXED_TYPE(BaconLspDiagnostic, bacon_lsp_diagnostic,
                    bacon_lsp_diagnostic_copy, bacon_lsp_diagnostic_free)

BaconLspDiagnostic *
bacon_lsp_diagnostic_new(guint        start_line,
                         guint        start_col,
                         guint        end_line,
                         guint        end_col,
                         gint         severity,
                         const gchar *message,
                         const gchar *code,
                         const gchar *source)
{
    BaconLspDiagnostic *d;

    d = g_new0(BaconLspDiagnostic, 1);
    d->start_line = start_line;
    d->start_col = start_col;
    d->end_line = end_line;
    d->end_col = end_col;
    d->severity = severity;
    d->message = g_strdup(message);
    d->code = g_strdup(code);
    d->source = g_strdup(source);
    return d;
}

BaconLspDiagnostic *
bacon_lsp_diagnostic_copy(const BaconLspDiagnostic *diag)
{
    if (diag == NULL)
        return NULL;
    return bacon_lsp_diagnostic_new(diag->start_line, diag->start_col,
                                    diag->end_line, diag->end_col,
                                    diag->severity, diag->message,
                                    diag->code, diag->source);
}

void
bacon_lsp_diagnostic_free(BaconLspDiagnostic *diag)
{
    if (diag == NULL)
        return;
    g_free(diag->message);
    g_free(diag->code);
    g_free(diag->source);
    g_free(diag);
}

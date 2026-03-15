/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-completion-provider.h - CrshCompletionProvider GInterface */

#ifndef CRSH_COMPLETION_PROVIDER_H
#define CRSH_COMPLETION_PROVIDER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_COMPLETION_PROVIDER (crsh_completion_provider_get_type())

G_DECLARE_INTERFACE(CrshCompletionProvider, crsh_completion_provider, CRSH, COMPLETION_PROVIDER, GObject)

/**
 * CrshCompletionProviderInterface:
 * @parent_iface: the parent interface
 * @complete: generates completion candidates for the current input
 *
 * The virtual function table for the #CrshCompletionProvider interface.
 * Completion providers generate tab-completion candidates based on
 * the current input line and cursor position. Multiple providers
 * may contribute candidates which are then merged and presented.
 */
struct _CrshCompletionProviderInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    GPtrArray * (*complete) (CrshCompletionProvider *self,
                             const gchar            *line,
                             guint                   cursor_pos);
};

/**
 * crsh_completion_provider_complete:
 * @self: a #CrshCompletionProvider
 * @line: the current input line
 * @cursor_pos: the cursor position within @line (byte offset)
 *
 * Generates tab-completion candidates for the given input line and
 * cursor position. The returned array contains completion strings
 * that could replace the word at the cursor.
 *
 * Returns: (transfer full) (element-type utf8) (nullable): an array
 *          of completion strings, or %NULL if no completions are
 *          available. Free with g_ptr_array_unref().
 */
GPtrArray *crsh_completion_provider_complete (CrshCompletionProvider *self,
                                             const gchar            *line,
                                             guint                   cursor_pos);

G_END_DECLS

#endif /* CRSH_COMPLETION_PROVIDER_H */

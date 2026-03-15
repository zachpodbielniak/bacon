/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-completion-provider.h - BaconCompletionProvider GInterface */

#ifndef BACON_COMPLETION_PROVIDER_H
#define BACON_COMPLETION_PROVIDER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_COMPLETION_PROVIDER (bacon_completion_provider_get_type())

G_DECLARE_INTERFACE(BaconCompletionProvider, bacon_completion_provider, BACON, COMPLETION_PROVIDER, GObject)

/**
 * BaconCompletionProviderInterface:
 * @parent_iface: the parent interface
 * @complete: generates completion candidates for the current input
 *
 * The virtual function table for the #BaconCompletionProvider interface.
 * Completion providers generate tab-completion candidates based on
 * the current input line and cursor position. Multiple providers
 * may contribute candidates which are then merged and presented.
 */
struct _BaconCompletionProviderInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    GPtrArray * (*complete) (BaconCompletionProvider *self,
                             const gchar            *line,
                             guint                   cursor_pos);
};

/**
 * bacon_completion_provider_complete:
 * @self: a #BaconCompletionProvider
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
GPtrArray *bacon_completion_provider_complete (BaconCompletionProvider *self,
                                             const gchar            *line,
                                             guint                   cursor_pos);

G_END_DECLS

#endif /* BACON_COMPLETION_PROVIDER_H */

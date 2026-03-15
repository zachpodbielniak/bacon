/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-prompt-provider.h - BaconPromptProvider GInterface */

#ifndef BACON_PROMPT_PROVIDER_H
#define BACON_PROMPT_PROVIDER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_PROMPT_PROVIDER (bacon_prompt_provider_get_type())

G_DECLARE_INTERFACE(BaconPromptProvider, bacon_prompt_provider, BACON, PROMPT_PROVIDER, GObject)

/**
 * BaconPromptProviderInterface:
 * @parent_iface: the parent interface
 * @render_prompt: generates the prompt string for display
 *
 * The virtual function table for the #BaconPromptProvider interface.
 * Prompt providers generate the command-line prompt string shown to
 * the user before each command input, incorporating information such
 * as the current directory, git status, or user-defined segments.
 */
struct _BaconPromptProviderInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*render_prompt) (BaconPromptProvider *self,
                              gpointer            shell);
};

/**
 * bacon_prompt_provider_render_prompt:
 * @self: a #BaconPromptProvider
 * @shell: the shell instance providing context for prompt rendering
 *
 * Generates the prompt string to display before the next command
 * input. The returned string may contain ANSI escape sequences for
 * coloring and formatting.
 *
 * Returns: (transfer full): the rendered prompt string, free with g_free()
 */
gchar *bacon_prompt_provider_render_prompt (BaconPromptProvider *self,
                                           gpointer            shell);

G_END_DECLS

#endif /* BACON_PROMPT_PROVIDER_H */

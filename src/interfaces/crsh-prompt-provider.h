/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-prompt-provider.h - CrshPromptProvider GInterface */

#ifndef CRSH_PROMPT_PROVIDER_H
#define CRSH_PROMPT_PROVIDER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_PROMPT_PROVIDER (crsh_prompt_provider_get_type())

G_DECLARE_INTERFACE(CrshPromptProvider, crsh_prompt_provider, CRSH, PROMPT_PROVIDER, GObject)

/**
 * CrshPromptProviderInterface:
 * @parent_iface: the parent interface
 * @render_prompt: generates the prompt string for display
 *
 * The virtual function table for the #CrshPromptProvider interface.
 * Prompt providers generate the command-line prompt string shown to
 * the user before each command input, incorporating information such
 * as the current directory, git status, or user-defined segments.
 */
struct _CrshPromptProviderInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gchar * (*render_prompt) (CrshPromptProvider *self,
                              gpointer            shell);
};

/**
 * crsh_prompt_provider_render_prompt:
 * @self: a #CrshPromptProvider
 * @shell: the shell instance providing context for prompt rendering
 *
 * Generates the prompt string to display before the next command
 * input. The returned string may contain ANSI escape sequences for
 * coloring and formatting.
 *
 * Returns: (transfer full): the rendered prompt string, free with g_free()
 */
gchar *crsh_prompt_provider_render_prompt (CrshPromptProvider *self,
                                           gpointer            shell);

G_END_DECLS

#endif /* CRSH_PROMPT_PROVIDER_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-prompt-provider.c - CrshPromptProvider GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-prompt-provider.h"

/**
 * SECTION:crsh-prompt-provider
 * @title: CrshPromptProvider
 * @short_description: Interface for generating the shell prompt
 *
 * #CrshPromptProvider is a GInterface for modules that generate the
 * command-line prompt displayed before each input. Implementations
 * can render prompts with directory information, version control
 * status, timestamps, or any other contextual information.
 *
 * Only one prompt provider is active at a time; modules register
 * as the prompt provider to override the default prompt.
 */

G_DEFINE_INTERFACE(CrshPromptProvider, crsh_prompt_provider, G_TYPE_OBJECT)

static void
crsh_prompt_provider_default_init(
    CrshPromptProviderInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gchar *
crsh_prompt_provider_render_prompt(
    CrshPromptProvider *self,
    gpointer            shell
){
    CrshPromptProviderInterface *iface;

    g_return_val_if_fail(CRSH_IS_PROMPT_PROVIDER(self), NULL);
    g_return_val_if_fail(shell != NULL, NULL);

    iface = CRSH_PROMPT_PROVIDER_GET_IFACE(self);
    g_return_val_if_fail(iface->render_prompt != NULL, NULL);

    return iface->render_prompt(self, shell);
}

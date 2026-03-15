/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-prompt-provider.c - BaconPromptProvider GInterface implementation */

#define BACON_COMPILATION
#include "bacon-prompt-provider.h"

/**
 * SECTION:bacon-prompt-provider
 * @title: BaconPromptProvider
 * @short_description: Interface for generating the shell prompt
 *
 * #BaconPromptProvider is a GInterface for modules that generate the
 * command-line prompt displayed before each input. Implementations
 * can render prompts with directory information, version control
 * status, timestamps, or any other contextual information.
 *
 * Only one prompt provider is active at a time; modules register
 * as the prompt provider to override the default prompt.
 */

G_DEFINE_INTERFACE(BaconPromptProvider, bacon_prompt_provider, G_TYPE_OBJECT)

static void
bacon_prompt_provider_default_init(
    BaconPromptProviderInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gchar *
bacon_prompt_provider_render_prompt(
    BaconPromptProvider *self,
    gpointer            shell
){
    BaconPromptProviderInterface *iface;

    g_return_val_if_fail(BACON_IS_PROMPT_PROVIDER(self), NULL);
    g_return_val_if_fail(shell != NULL, NULL);

    iface = BACON_PROMPT_PROVIDER_GET_IFACE(self);
    g_return_val_if_fail(iface->render_prompt != NULL, NULL);

    return iface->render_prompt(self, shell);
}

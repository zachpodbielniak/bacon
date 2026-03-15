/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-completion-provider.c - BaconCompletionProvider GInterface implementation */

#define BACON_COMPILATION
#include "bacon-completion-provider.h"

/**
 * SECTION:bacon-completion-provider
 * @title: BaconCompletionProvider
 * @short_description: Interface for tab-completion generation
 *
 * #BaconCompletionProvider is a GInterface for modules that generate
 * tab-completion candidates. Implementations can complete file paths,
 * command names, option flags, git branches, or any other domain-
 * specific completions.
 *
 * Multiple completion providers may be registered simultaneously;
 * the shell merges their results and presents a unified list.
 */

G_DEFINE_INTERFACE(BaconCompletionProvider, bacon_completion_provider, G_TYPE_OBJECT)

static void
bacon_completion_provider_default_init(
    BaconCompletionProviderInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

GPtrArray *
bacon_completion_provider_complete(
    BaconCompletionProvider *self,
    const gchar            *line,
    guint                   cursor_pos
){
    BaconCompletionProviderInterface *iface;

    g_return_val_if_fail(BACON_IS_COMPLETION_PROVIDER(self), NULL);
    g_return_val_if_fail(line != NULL, NULL);

    iface = BACON_COMPLETION_PROVIDER_GET_IFACE(self);
    g_return_val_if_fail(iface->complete != NULL, NULL);

    return iface->complete(self, line, cursor_pos);
}

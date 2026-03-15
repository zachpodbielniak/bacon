/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-completion-provider.c - CrshCompletionProvider GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-completion-provider.h"

/**
 * SECTION:crsh-completion-provider
 * @title: CrshCompletionProvider
 * @short_description: Interface for tab-completion generation
 *
 * #CrshCompletionProvider is a GInterface for modules that generate
 * tab-completion candidates. Implementations can complete file paths,
 * command names, option flags, git branches, or any other domain-
 * specific completions.
 *
 * Multiple completion providers may be registered simultaneously;
 * the shell merges their results and presents a unified list.
 */

G_DEFINE_INTERFACE(CrshCompletionProvider, crsh_completion_provider, G_TYPE_OBJECT)

static void
crsh_completion_provider_default_init(
    CrshCompletionProviderInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

GPtrArray *
crsh_completion_provider_complete(
    CrshCompletionProvider *self,
    const gchar            *line,
    guint                   cursor_pos
){
    CrshCompletionProviderInterface *iface;

    g_return_val_if_fail(CRSH_IS_COMPLETION_PROVIDER(self), NULL);
    g_return_val_if_fail(line != NULL, NULL);

    iface = CRSH_COMPLETION_PROVIDER_GET_IFACE(self);
    g_return_val_if_fail(iface->complete != NULL, NULL);

    return iface->complete(self, line, cursor_pos);
}

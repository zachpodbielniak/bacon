/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-completion.c - Tab completion candidate boxed type implementation */

#define BACON_COMPILATION
#include "bacon-completion.h"

/**
 * SECTION:bacon-completion
 * @title: BaconCompletion
 * @short_description: A tab completion candidate
 *
 * #BaconCompletion represents a single candidate in the tab completion
 * system. It carries the insertion text, a display string for menus,
 * an optional description, and the kind of entity being completed.
 */

G_DEFINE_BOXED_TYPE(BaconCompletion, bacon_completion,
                    bacon_completion_copy, bacon_completion_free)

BaconCompletion *
bacon_completion_new(const gchar        *text,
                    const gchar        *display,
                    const gchar        *description,
                    BaconCompletionKind  kind)
{
    BaconCompletion *comp;

    g_return_val_if_fail(text != NULL, NULL);

    comp = g_slice_new0(BaconCompletion);
    comp->text        = g_strdup(text);
    comp->display     = g_strdup(display);
    comp->description = g_strdup(description);
    comp->kind        = kind;

    return comp;
}

BaconCompletion *
bacon_completion_copy(const BaconCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return bacon_completion_new(comp->text,
                               comp->display,
                               comp->description,
                               comp->kind);
}

void
bacon_completion_free(BaconCompletion *comp)
{
    if (comp == NULL)
        return;

    g_free(comp->text);
    g_free(comp->display);
    g_free(comp->description);
    g_slice_free(BaconCompletion, comp);
}

const gchar *
bacon_completion_get_text(const BaconCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->text;
}

const gchar *
bacon_completion_get_display(const BaconCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->display;
}

const gchar *
bacon_completion_get_description(const BaconCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->description;
}

BaconCompletionKind
bacon_completion_get_kind(const BaconCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, BACON_COMPLETION_COMMAND);

    return comp->kind;
}

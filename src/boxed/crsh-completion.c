/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-completion.c - Tab completion candidate boxed type implementation */

#define CRSH_COMPILATION
#include "crsh-completion.h"

/**
 * SECTION:crsh-completion
 * @title: CrshCompletion
 * @short_description: A tab completion candidate
 *
 * #CrshCompletion represents a single candidate in the tab completion
 * system. It carries the insertion text, a display string for menus,
 * an optional description, and the kind of entity being completed.
 */

G_DEFINE_BOXED_TYPE(CrshCompletion, crsh_completion,
                    crsh_completion_copy, crsh_completion_free)

CrshCompletion *
crsh_completion_new(const gchar        *text,
                    const gchar        *display,
                    const gchar        *description,
                    CrshCompletionKind  kind)
{
    CrshCompletion *comp;

    g_return_val_if_fail(text != NULL, NULL);

    comp = g_slice_new0(CrshCompletion);
    comp->text        = g_strdup(text);
    comp->display     = g_strdup(display);
    comp->description = g_strdup(description);
    comp->kind        = kind;

    return comp;
}

CrshCompletion *
crsh_completion_copy(const CrshCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return crsh_completion_new(comp->text,
                               comp->display,
                               comp->description,
                               comp->kind);
}

void
crsh_completion_free(CrshCompletion *comp)
{
    if (comp == NULL)
        return;

    g_free(comp->text);
    g_free(comp->display);
    g_free(comp->description);
    g_slice_free(CrshCompletion, comp);
}

const gchar *
crsh_completion_get_text(const CrshCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->text;
}

const gchar *
crsh_completion_get_display(const CrshCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->display;
}

const gchar *
crsh_completion_get_description(const CrshCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, NULL);

    return comp->description;
}

CrshCompletionKind
crsh_completion_get_kind(const CrshCompletion *comp)
{
    g_return_val_if_fail(comp != NULL, CRSH_COMPLETION_COMMAND);

    return comp->kind;
}

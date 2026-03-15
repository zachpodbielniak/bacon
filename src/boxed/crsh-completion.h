/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-completion.h - Tab completion candidate boxed type */

#ifndef CRSH_COMPLETION_H
#define CRSH_COMPLETION_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_COMPLETION (crsh_completion_get_type())

GType crsh_completion_get_type (void) G_GNUC_CONST;

/**
 * CrshCompletionKind:
 * @CRSH_COMPLETION_COMMAND: An executable command.
 * @CRSH_COMPLETION_FILE: A regular file.
 * @CRSH_COMPLETION_DIRECTORY: A directory.
 * @CRSH_COMPLETION_VARIABLE: A shell variable.
 * @CRSH_COMPLETION_ALIAS: A shell alias.
 * @CRSH_COMPLETION_FUNCTION: A shell function.
 * @CRSH_COMPLETION_KEYWORD: A shell keyword (if, then, etc.).
 * @CRSH_COMPLETION_CUSTOM: A module-provided custom completion.
 *
 * The kind of entity a tab completion candidate represents.
 */
typedef enum
{
    CRSH_COMPLETION_COMMAND,
    CRSH_COMPLETION_FILE,
    CRSH_COMPLETION_DIRECTORY,
    CRSH_COMPLETION_VARIABLE,
    CRSH_COMPLETION_ALIAS,
    CRSH_COMPLETION_FUNCTION,
    CRSH_COMPLETION_KEYWORD,
    CRSH_COMPLETION_CUSTOM
} CrshCompletionKind;

/**
 * CrshCompletion:
 *
 * A single tab completion candidate. Contains the replacement text,
 * a display string for the completion menu, an optional description,
 * and the kind of entity being completed.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _CrshCompletion
{
    gchar              *text;
    gchar              *display;
    gchar              *description;
    CrshCompletionKind  kind;
};

/**
 * crsh_completion_new:
 * @text: the text to insert on completion
 * @display: (nullable): display string for the completion menu, or %NULL to use @text
 * @description: (nullable): description shown alongside the completion
 * @kind: the kind of completion
 *
 * Creates a new #CrshCompletion. All strings are copied.
 *
 * Returns: (transfer full): a newly allocated #CrshCompletion.
 *     Free with crsh_completion_free().
 */
CrshCompletion *crsh_completion_new (const gchar        *text,
                                      const gchar        *display,
                                      const gchar        *description,
                                      CrshCompletionKind  kind);

/**
 * crsh_completion_copy:
 * @comp: a #CrshCompletion
 *
 * Creates a deep copy of @comp.
 *
 * Returns: (transfer full): a newly allocated copy of @comp.
 *     Free with crsh_completion_free().
 */
CrshCompletion *crsh_completion_copy (const CrshCompletion *comp);

/**
 * crsh_completion_free:
 * @comp: (nullable): a #CrshCompletion, or %NULL
 *
 * Frees all resources associated with @comp. If @comp is %NULL,
 * this function does nothing.
 */
void crsh_completion_free (CrshCompletion *comp);

/**
 * crsh_completion_get_text:
 * @comp: a #CrshCompletion
 *
 * Returns: (transfer none): the completion text to insert
 */
const gchar *crsh_completion_get_text (const CrshCompletion *comp);

/**
 * crsh_completion_get_display:
 * @comp: a #CrshCompletion
 *
 * Returns: (transfer none) (nullable): the display string, or %NULL
 */
const gchar *crsh_completion_get_display (const CrshCompletion *comp);

/**
 * crsh_completion_get_description:
 * @comp: a #CrshCompletion
 *
 * Returns: (transfer none) (nullable): the description string, or %NULL
 */
const gchar *crsh_completion_get_description (const CrshCompletion *comp);

/**
 * crsh_completion_get_kind:
 * @comp: a #CrshCompletion
 *
 * Returns: the #CrshCompletionKind of this completion
 */
CrshCompletionKind crsh_completion_get_kind (const CrshCompletion *comp);

G_END_DECLS

#endif /* CRSH_COMPLETION_H */

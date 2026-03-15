/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-completion.h - Tab completion candidate boxed type */

#ifndef BACON_COMPLETION_H
#define BACON_COMPLETION_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_COMPLETION (bacon_completion_get_type())

GType bacon_completion_get_type (void) G_GNUC_CONST;

/**
 * BaconCompletionKind:
 * @BACON_COMPLETION_COMMAND: An executable command.
 * @BACON_COMPLETION_FILE: A regular file.
 * @BACON_COMPLETION_DIRECTORY: A directory.
 * @BACON_COMPLETION_VARIABLE: A shell variable.
 * @BACON_COMPLETION_ALIAS: A shell alias.
 * @BACON_COMPLETION_FUNCTION: A shell function.
 * @BACON_COMPLETION_KEYWORD: A shell keyword (if, then, etc.).
 * @BACON_COMPLETION_CUSTOM: A module-provided custom completion.
 *
 * The kind of entity a tab completion candidate represents.
 */
typedef enum
{
    BACON_COMPLETION_COMMAND,
    BACON_COMPLETION_FILE,
    BACON_COMPLETION_DIRECTORY,
    BACON_COMPLETION_VARIABLE,
    BACON_COMPLETION_ALIAS,
    BACON_COMPLETION_FUNCTION,
    BACON_COMPLETION_KEYWORD,
    BACON_COMPLETION_CUSTOM
} BaconCompletionKind;

/**
 * BaconCompletion:
 *
 * A single tab completion candidate. Contains the replacement text,
 * a display string for the completion menu, an optional description,
 * and the kind of entity being completed.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconCompletion
{
    gchar              *text;
    gchar              *display;
    gchar              *description;
    BaconCompletionKind  kind;
};

/**
 * bacon_completion_new:
 * @text: the text to insert on completion
 * @display: (nullable): display string for the completion menu, or %NULL to use @text
 * @description: (nullable): description shown alongside the completion
 * @kind: the kind of completion
 *
 * Creates a new #BaconCompletion. All strings are copied.
 *
 * Returns: (transfer full): a newly allocated #BaconCompletion.
 *     Free with bacon_completion_free().
 */
BaconCompletion *bacon_completion_new (const gchar        *text,
                                      const gchar        *display,
                                      const gchar        *description,
                                      BaconCompletionKind  kind);

/**
 * bacon_completion_copy:
 * @comp: a #BaconCompletion
 *
 * Creates a deep copy of @comp.
 *
 * Returns: (transfer full): a newly allocated copy of @comp.
 *     Free with bacon_completion_free().
 */
BaconCompletion *bacon_completion_copy (const BaconCompletion *comp);

/**
 * bacon_completion_free:
 * @comp: (nullable): a #BaconCompletion, or %NULL
 *
 * Frees all resources associated with @comp. If @comp is %NULL,
 * this function does nothing.
 */
void bacon_completion_free (BaconCompletion *comp);

/**
 * bacon_completion_get_text:
 * @comp: a #BaconCompletion
 *
 * Returns: (transfer none): the completion text to insert
 */
const gchar *bacon_completion_get_text (const BaconCompletion *comp);

/**
 * bacon_completion_get_display:
 * @comp: a #BaconCompletion
 *
 * Returns: (transfer none) (nullable): the display string, or %NULL
 */
const gchar *bacon_completion_get_display (const BaconCompletion *comp);

/**
 * bacon_completion_get_description:
 * @comp: a #BaconCompletion
 *
 * Returns: (transfer none) (nullable): the description string, or %NULL
 */
const gchar *bacon_completion_get_description (const BaconCompletion *comp);

/**
 * bacon_completion_get_kind:
 * @comp: a #BaconCompletion
 *
 * Returns: the #BaconCompletionKind of this completion
 */
BaconCompletionKind bacon_completion_get_kind (const BaconCompletion *comp);

G_END_DECLS

#endif /* BACON_COMPLETION_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-tab-complete.h - Readline tab completion engine */

#ifndef BACON_TAB_COMPLETE_H
#define BACON_TAB_COMPLETE_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

/**
 * BaconCompleteContext:
 * @BACON_COMPLETE_COMMAND: Completing a command name (first word).
 * @BACON_COMPLETE_ARGUMENT: Completing a command argument.
 * @BACON_COMPLETE_VARIABLE: Completing a $variable name.
 * @BACON_COMPLETE_C_TYPE: Completing a C type keyword.
 * @BACON_COMPLETE_C_FUNC: Completing a C/GLib function name.
 *
 * Describes what kind of completion is expected at the cursor.
 */
typedef enum
{
    BACON_COMPLETE_COMMAND,
    BACON_COMPLETE_ARGUMENT,
    BACON_COMPLETE_VARIABLE,
    BACON_COMPLETE_C_TYPE,
    BACON_COMPLETE_C_FUNC
} BaconCompleteContext;

/**
 * bacon_tab_complete_init:
 * @shell: the #BaconShell to complete against
 *
 * Installs the readline completion hooks.  Must be called before
 * entering the readline loop (i.e. before the first readline() call).
 */
void bacon_tab_complete_init (BaconShell *shell);

/**
 * bacon_tab_complete_detect_context:
 * @line: the full input line
 * @cursor_pos: cursor byte offset in @line
 * @word_start: (out): byte offset where the current word begins
 *
 * Determines the completion context at the given cursor position.
 *
 * Returns: the #BaconCompleteContext
 */
BaconCompleteContext bacon_tab_complete_detect_context (const gchar *line,
                                                        guint        cursor_pos,
                                                        guint       *word_start);

/**
 * bacon_tab_complete_generate:
 * @line: the full input line
 * @cursor_pos: cursor byte offset in @line
 * @shell: the #BaconShell for context (aliases, builtins, env, modules)
 *
 * Generates a sorted, deduplicated list of completion candidates for
 * the word at the cursor position.  This is the testable core of the
 * completion engine — it does not depend on readline globals.
 *
 * Returns: (transfer full) (element-type utf8) (nullable): a #GPtrArray
 *          of completion strings, or %NULL if no completions found.
 *          Free with g_ptr_array_unref().
 */
GPtrArray *bacon_tab_complete_generate (const gchar *line,
                                        guint        cursor_pos,
                                        BaconShell  *shell);

/**
 * bacon_tab_complete_reset:
 *
 * Resets any stale tab-completion generator state.  Call this after
 * an interrupted readline session (e.g. Ctrl+C) so that the next
 * completion starts clean.
 */
void bacon_tab_complete_reset (void);

G_END_DECLS

#endif /* BACON_TAB_COMPLETE_H */

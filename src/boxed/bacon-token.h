/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-token.h - Lexer token boxed type */

#ifndef BACON_TOKEN_H
#define BACON_TOKEN_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_TOKEN (bacon_token_get_type())

GType bacon_token_get_type (void) G_GNUC_CONST;

/**
 * BaconToken:
 *
 * A single token produced by the shell lexer. Contains the token type,
 * source text, and position information for error reporting.
 *
 * #BaconToken also carries a @globbable flag for WORD tokens: it is %TRUE
 * when the word contains at least one glob metacharacter that appeared
 * *outside* of any quoting (single, double, ANSI-C, or backslash escape).
 * Filename expansion only applies to words with @globbable set, so that
 * quoted patterns like `"*.c"` are preserved literally while bare `*.c`
 * is expanded — matching POSIX/bash semantics.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconToken
{
    BaconTokenType type;
    gchar        *text;
    guint         line;
    guint         column;
    guint         length;
    gboolean      globbable;
};

/**
 * bacon_token_new:
 * @type: the token type
 * @text: the source text of this token
 * @line: line number (1-based)
 * @column: column number (1-based)
 * @length: length in bytes of the token text
 *
 * Creates a new #BaconToken. The @text string is copied.
 *
 * Returns: (transfer full): a newly allocated #BaconToken.
 *     Free with bacon_token_free().
 */
BaconToken *bacon_token_new (BaconTokenType  type,
                            const gchar   *text,
                            guint          line,
                            guint          column,
                            guint          length);

/**
 * bacon_token_new_full:
 * @type: the token type
 * @text: the source text of this token
 * @line: line number (1-based)
 * @column: column number (1-based)
 * @length: length in bytes of the token text
 * @globbable: %TRUE if this WORD contains unquoted glob metacharacters
 *
 * Like bacon_token_new(), but also sets the @globbable flag. Only meaningful
 * for %BACON_TOKEN_WORD tokens; other token types should pass %FALSE.
 *
 * Returns: (transfer full): a newly allocated #BaconToken.
 *     Free with bacon_token_free().
 */
BaconToken *bacon_token_new_full (BaconTokenType  type,
                                  const gchar   *text,
                                  guint          line,
                                  guint          column,
                                  guint          length,
                                  gboolean       globbable);

/**
 * bacon_token_copy:
 * @token: a #BaconToken
 *
 * Creates a deep copy of @token.
 *
 * Returns: (transfer full): a newly allocated copy of @token.
 *     Free with bacon_token_free().
 */
BaconToken *bacon_token_copy (const BaconToken *token);

/**
 * bacon_token_free:
 * @token: (nullable): a #BaconToken, or %NULL
 *
 * Frees all resources associated with @token. If @token is %NULL,
 * this function does nothing.
 */
void bacon_token_free (BaconToken *token);

/**
 * bacon_token_get_token_type:
 * @token: a #BaconToken
 *
 * Returns: the #BaconTokenType of this token
 */
BaconTokenType bacon_token_get_token_type (const BaconToken *token);

/**
 * bacon_token_get_text:
 * @token: a #BaconToken
 *
 * Returns: (transfer none): the source text of this token
 */
const gchar *bacon_token_get_text (const BaconToken *token);

/**
 * bacon_token_get_line:
 * @token: a #BaconToken
 *
 * Returns: the 1-based line number where this token appears
 */
guint bacon_token_get_line (const BaconToken *token);

/**
 * bacon_token_get_column:
 * @token: a #BaconToken
 *
 * Returns: the 1-based column number where this token starts
 */
guint bacon_token_get_column (const BaconToken *token);

/**
 * bacon_token_get_length:
 * @token: a #BaconToken
 *
 * Returns: the byte length of the token text
 */
guint bacon_token_get_length (const BaconToken *token);

/**
 * bacon_token_get_globbable:
 * @token: a #BaconToken
 *
 * Returns whether this WORD token is eligible for filename expansion:
 * %TRUE if the word contains at least one glob metacharacter that was
 * not inside any quoting. Non-WORD tokens always return %FALSE.
 *
 * Returns: the globbable flag
 */
gboolean bacon_token_get_globbable (const BaconToken *token);

G_END_DECLS

#endif /* BACON_TOKEN_H */

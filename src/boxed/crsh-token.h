/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-token.h - Lexer token boxed type */

#ifndef CRSH_TOKEN_H
#define CRSH_TOKEN_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_TOKEN (crsh_token_get_type())

GType crsh_token_get_type (void) G_GNUC_CONST;

/**
 * CrshToken:
 *
 * A single token produced by the shell lexer. Contains the token type,
 * source text, and position information for error reporting.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _CrshToken
{
    CrshTokenType type;
    gchar        *text;
    guint         line;
    guint         column;
    guint         length;
};

/**
 * crsh_token_new:
 * @type: the token type
 * @text: the source text of this token
 * @line: line number (1-based)
 * @column: column number (1-based)
 * @length: length in bytes of the token text
 *
 * Creates a new #CrshToken. The @text string is copied.
 *
 * Returns: (transfer full): a newly allocated #CrshToken.
 *     Free with crsh_token_free().
 */
CrshToken *crsh_token_new (CrshTokenType  type,
                            const gchar   *text,
                            guint          line,
                            guint          column,
                            guint          length);

/**
 * crsh_token_copy:
 * @token: a #CrshToken
 *
 * Creates a deep copy of @token.
 *
 * Returns: (transfer full): a newly allocated copy of @token.
 *     Free with crsh_token_free().
 */
CrshToken *crsh_token_copy (const CrshToken *token);

/**
 * crsh_token_free:
 * @token: (nullable): a #CrshToken, or %NULL
 *
 * Frees all resources associated with @token. If @token is %NULL,
 * this function does nothing.
 */
void crsh_token_free (CrshToken *token);

/**
 * crsh_token_get_token_type:
 * @token: a #CrshToken
 *
 * Returns: the #CrshTokenType of this token
 */
CrshTokenType crsh_token_get_token_type (const CrshToken *token);

/**
 * crsh_token_get_text:
 * @token: a #CrshToken
 *
 * Returns: (transfer none): the source text of this token
 */
const gchar *crsh_token_get_text (const CrshToken *token);

/**
 * crsh_token_get_line:
 * @token: a #CrshToken
 *
 * Returns: the 1-based line number where this token appears
 */
guint crsh_token_get_line (const CrshToken *token);

/**
 * crsh_token_get_column:
 * @token: a #CrshToken
 *
 * Returns: the 1-based column number where this token starts
 */
guint crsh_token_get_column (const CrshToken *token);

/**
 * crsh_token_get_length:
 * @token: a #CrshToken
 *
 * Returns: the byte length of the token text
 */
guint crsh_token_get_length (const CrshToken *token);

G_END_DECLS

#endif /* CRSH_TOKEN_H */

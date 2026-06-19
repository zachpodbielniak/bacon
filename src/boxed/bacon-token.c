/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-token.c - Lexer token boxed type implementation */

#define BACON_COMPILATION
#include "bacon-token.h"

#include <string.h>

/**
 * SECTION:bacon-token
 * @title: BaconToken
 * @short_description: A single lexer token
 *
 * #BaconToken represents one token from the shell lexer, carrying
 * the token type, source text, and position information for
 * diagnostics and error reporting.
 */

G_DEFINE_BOXED_TYPE(BaconToken, bacon_token,
                    bacon_token_copy, bacon_token_free)

BaconToken *
bacon_token_new(BaconTokenType  type,
               const gchar   *text,
               guint          line,
               guint          column,
               guint          length)
{
    return bacon_token_new_full(type, text, line, column, length, FALSE);
}

BaconToken *
bacon_token_new_full(BaconTokenType  type,
                     const gchar   *text,
                     guint          line,
                     guint          column,
                     guint          length,
                     gboolean       globbable)
{
    BaconToken *token;

    token = g_slice_new0(BaconToken);
    token->type      = type;
    token->text      = g_strdup(text);
    token->line      = line;
    token->column    = column;
    token->length    = length;
    token->globbable = globbable;

    return token;
}

BaconToken *
bacon_token_copy(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, NULL);

    return bacon_token_new_full(token->type,
                                token->text,
                                token->line,
                                token->column,
                                token->length,
                                token->globbable);
}

void
bacon_token_free(BaconToken *token)
{
    if (token == NULL)
        return;

    g_free(token->text);
    g_slice_free(BaconToken, token);
}

BaconTokenType
bacon_token_get_token_type(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, BACON_TOKEN_EOF);

    return token->type;
}

const gchar *
bacon_token_get_text(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, NULL);

    return token->text;
}

guint
bacon_token_get_line(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->line;
}

guint
bacon_token_get_column(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->column;
}

guint
bacon_token_get_length(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->length;
}

gboolean
bacon_token_get_globbable(const BaconToken *token)
{
    g_return_val_if_fail(token != NULL, FALSE);

    return token->globbable;
}

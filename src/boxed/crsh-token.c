/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-token.c - Lexer token boxed type implementation */

#define CRSH_COMPILATION
#include "crsh-token.h"

#include <string.h>

/**
 * SECTION:crsh-token
 * @title: CrshToken
 * @short_description: A single lexer token
 *
 * #CrshToken represents one token from the shell lexer, carrying
 * the token type, source text, and position information for
 * diagnostics and error reporting.
 */

G_DEFINE_BOXED_TYPE(CrshToken, crsh_token,
                    crsh_token_copy, crsh_token_free)

CrshToken *
crsh_token_new(CrshTokenType  type,
               const gchar   *text,
               guint          line,
               guint          column,
               guint          length)
{
    CrshToken *token;

    token = g_slice_new0(CrshToken);
    token->type   = type;
    token->text   = g_strdup(text);
    token->line   = line;
    token->column = column;
    token->length = length;

    return token;
}

CrshToken *
crsh_token_copy(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, NULL);

    return crsh_token_new(token->type,
                          token->text,
                          token->line,
                          token->column,
                          token->length);
}

void
crsh_token_free(CrshToken *token)
{
    if (token == NULL)
        return;

    g_free(token->text);
    g_slice_free(CrshToken, token);
}

CrshTokenType
crsh_token_get_token_type(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, CRSH_TOKEN_EOF);

    return token->type;
}

const gchar *
crsh_token_get_text(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, NULL);

    return token->text;
}

guint
crsh_token_get_line(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->line;
}

guint
crsh_token_get_column(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->column;
}

guint
crsh_token_get_length(const CrshToken *token)
{
    g_return_val_if_fail(token != NULL, 0);

    return token->length;
}

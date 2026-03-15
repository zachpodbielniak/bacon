/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-parser.c - Tests for the parser/tokenizer */

#define BACON_COMPILATION

#include <glib.h>
#include <string.h>
#include <stdlib.h>

#include "../src/bacon-types.h"
#include "../src/boxed/bacon-token.h"

/*
 * Minimal tokenizer for testing purposes.
 *
 * The full BaconParser is not yet connected, so we implement a
 * lightweight tokenizer here that exercises the BaconToken boxed
 * type and demonstrates the expected token output.
 */

typedef struct {
    const gchar *input;
    gsize        pos;
    guint        line;
    guint        column;
} Lexer;

static void
lexer_init(Lexer *lex, const gchar *input)
{
    lex->input  = input;
    lex->pos    = 0;
    lex->line   = 1;
    lex->column = 1;
}

static void
lexer_skip_whitespace(Lexer *lex)
{
    while (lex->input[lex->pos] == ' ' || lex->input[lex->pos] == '\t') {
        lex->pos++;
        lex->column++;
    }
}

static BaconToken *
lexer_next(Lexer *lex)
{
    const gchar *s;
    guint start_col;
    gchar c;

    lexer_skip_whitespace(lex);

    s = lex->input + lex->pos;
    start_col = lex->column;
    c = *s;

    if (c == '\0') {
        return bacon_token_new(BACON_TOKEN_EOF, "", lex->line, start_col, 0);
    }

    if (c == '\n') {
        lex->pos++;
        lex->line++;
        lex->column = 1;
        return bacon_token_new(BACON_TOKEN_NEWLINE, "\n", lex->line - 1, start_col, 1);
    }

    /* Two-character operators */
    if (c == '&' && s[1] == '&') {
        lex->pos += 2;
        lex->column += 2;
        return bacon_token_new(BACON_TOKEN_AND, "&&", lex->line, start_col, 2);
    }
    if (c == '|' && s[1] == '|') {
        lex->pos += 2;
        lex->column += 2;
        return bacon_token_new(BACON_TOKEN_OR, "||", lex->line, start_col, 2);
    }
    if (c == '>' && s[1] == '>') {
        lex->pos += 2;
        lex->column += 2;
        return bacon_token_new(BACON_TOKEN_REDIRECT_APPEND, ">>", lex->line, start_col, 2);
    }
    if (c == '<' && s[1] == '<') {
        lex->pos += 2;
        lex->column += 2;
        return bacon_token_new(BACON_TOKEN_HEREDOC, "<<", lex->line, start_col, 2);
    }
    if (c == '2' && s[1] == '>') {
        lex->pos += 2;
        lex->column += 2;
        return bacon_token_new(BACON_TOKEN_REDIRECT_ERR, "2>", lex->line, start_col, 2);
    }

    /* Single-character operators */
    if (c == '|') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_PIPE, "|", lex->line, start_col, 1);
    }
    if (c == '&') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_AMPERSAND, "&", lex->line, start_col, 1);
    }
    if (c == ';') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_SEMICOLON, ";", lex->line, start_col, 1);
    }
    if (c == '>') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_REDIRECT_OUT, ">", lex->line, start_col, 1);
    }
    if (c == '<') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_REDIRECT_IN, "<", lex->line, start_col, 1);
    }
    if (c == '(') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_LPAREN, "(", lex->line, start_col, 1);
    }
    if (c == ')') {
        lex->pos++;
        lex->column++;
        return bacon_token_new(BACON_TOKEN_RPAREN, ")", lex->line, start_col, 1);
    }

    /* Quoted strings */
    if (c == '"') {
        GString *buf;
        BaconToken *token;

        buf = g_string_new(NULL);
        lex->pos++;
        lex->column++;

        while (lex->input[lex->pos] != '\0' && lex->input[lex->pos] != '"') {
            if (lex->input[lex->pos] == '\\' && lex->input[lex->pos + 1] != '\0') {
                lex->pos++;
                lex->column++;
            }
            g_string_append_c(buf, lex->input[lex->pos]);
            lex->pos++;
            lex->column++;
        }

        if (lex->input[lex->pos] == '"') {
            lex->pos++;
            lex->column++;
        }

        token = bacon_token_new(BACON_TOKEN_WORD, buf->str, lex->line,
                                start_col, (guint)buf->len);
        g_string_free(buf, TRUE);
        return token;
    }

    if (c == '\'') {
        GString *buf;
        BaconToken *token;

        buf = g_string_new(NULL);
        lex->pos++;
        lex->column++;

        while (lex->input[lex->pos] != '\0' && lex->input[lex->pos] != '\'') {
            g_string_append_c(buf, lex->input[lex->pos]);
            lex->pos++;
            lex->column++;
        }

        if (lex->input[lex->pos] == '\'') {
            lex->pos++;
            lex->column++;
        }

        token = bacon_token_new(BACON_TOKEN_WORD, buf->str, lex->line,
                                start_col, (guint)buf->len);
        g_string_free(buf, TRUE);
        return token;
    }

    /* Regular word */
    {
        GString *buf;
        BaconToken *token;

        buf = g_string_new(NULL);

        while (lex->input[lex->pos] != '\0' &&
               lex->input[lex->pos] != ' '  &&
               lex->input[lex->pos] != '\t' &&
               lex->input[lex->pos] != '\n' &&
               lex->input[lex->pos] != '|'  &&
               lex->input[lex->pos] != '&'  &&
               lex->input[lex->pos] != ';'  &&
               lex->input[lex->pos] != '>'  &&
               lex->input[lex->pos] != '<'  &&
               lex->input[lex->pos] != '('  &&
               lex->input[lex->pos] != ')') {
            if (lex->input[lex->pos] == '\\' &&
                lex->input[lex->pos + 1] != '\0') {
                /* Escaped character: skip backslash, take next char */
                lex->pos++;
                lex->column++;
            }
            g_string_append_c(buf, lex->input[lex->pos]);
            lex->pos++;
            lex->column++;
        }

        token = bacon_token_new(BACON_TOKEN_WORD, buf->str, lex->line,
                                start_col, (guint)buf->len);
        g_string_free(buf, TRUE);
        return token;
    }
}

static GPtrArray *
tokenize(const gchar *input)
{
    Lexer lex;
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = g_ptr_array_new_with_free_func((GDestroyNotify)bacon_token_free);
    lexer_init(&lex, input);

    do {
        tok = lexer_next(&lex);
        g_ptr_array_add(tokens, tok);
    } while (bacon_token_get_token_type(tok) != BACON_TOKEN_EOF);

    return tokens;
}

/* --- Expansion helpers --- */

static gchar *
expand_tilde(const gchar *word)
{
    const gchar *home;

    if (word[0] != '~')
        return g_strdup(word);

    home = g_getenv("HOME");
    if (home == NULL)
        home = g_get_home_dir();

    if (word[1] == '\0')
        return g_strdup(home);

    if (word[1] == '/')
        return g_strdup_printf("%s%s", home, word + 1);

    return g_strdup(word);
}

static gchar *
expand_variable(const gchar *word)
{
    const gchar *var_name;
    const gchar *val;

    if (word[0] != '$')
        return g_strdup(word);

    var_name = word + 1;
    val = g_getenv(var_name);
    if (val != NULL)
        return g_strdup(val);

    return g_strdup("");
}

/* --- Test cases --- */

static void
test_tokenize_simple(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("ls -la");

    /* Should have: WORD("ls"), WORD("-la"), EOF */
    g_assert_cmpuint(tokens->len, ==, 3);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "ls");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "-la");

    tok = g_ptr_array_index(tokens, 2);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_EOF);

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_pipe(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("ls | grep foo");

    /* WORD("ls"), PIPE, WORD("grep"), WORD("foo"), EOF */
    g_assert_cmpuint(tokens->len, ==, 5);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "ls");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_PIPE);

    tok = g_ptr_array_index(tokens, 2);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "grep");

    tok = g_ptr_array_index(tokens, 3);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "foo");

    tok = g_ptr_array_index(tokens, 4);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_EOF);

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_redirect(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("echo hello > file");

    /* WORD("echo"), WORD("hello"), REDIRECT_OUT, WORD("file"), EOF */
    g_assert_cmpuint(tokens->len, ==, 5);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "echo");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "hello");

    tok = g_ptr_array_index(tokens, 2);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_REDIRECT_OUT);

    tok = g_ptr_array_index(tokens, 3);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "file");

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_and_or(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("cmd1 && cmd2 || cmd3");

    /* WORD, AND, WORD, OR, WORD, EOF */
    g_assert_cmpuint(tokens->len, ==, 6);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "cmd1");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_AND);

    tok = g_ptr_array_index(tokens, 2);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "cmd2");

    tok = g_ptr_array_index(tokens, 3);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_OR);

    tok = g_ptr_array_index(tokens, 4);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "cmd3");

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_quotes(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("echo \"hello world\"");

    /* WORD("echo"), WORD("hello world"), EOF */
    g_assert_cmpuint(tokens->len, ==, 3);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "echo");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "hello world");

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_single_quotes(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("echo 'hello world'");

    /* WORD("echo"), WORD("hello world"), EOF */
    g_assert_cmpuint(tokens->len, ==, 3);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "echo");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "hello world");

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_escaped(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("echo hello\\ world");

    /* WORD("echo"), WORD("hello world"), EOF */
    g_assert_cmpuint(tokens->len, ==, 3);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "echo");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "hello world");

    g_ptr_array_unref(tokens);
}

static void
test_tokenize_background(void)
{
    GPtrArray *tokens;
    BaconToken *tok;

    tokens = tokenize("cmd &");

    /* WORD("cmd"), AMPERSAND, EOF */
    g_assert_cmpuint(tokens->len, ==, 3);

    tok = g_ptr_array_index(tokens, 0);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
    g_assert_cmpstr(bacon_token_get_text(tok), ==, "cmd");

    tok = g_ptr_array_index(tokens, 1);
    g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_AMPERSAND);

    g_ptr_array_unref(tokens);
}

static void
test_expand_tilde_test(void)
{
    const gchar *home;
    gchar *result;

    home = g_getenv("HOME");
    if (home == NULL)
        home = g_get_home_dir();

    result = expand_tilde("~");
    g_assert_cmpstr(result, ==, home);
    g_free(result);

    result = expand_tilde("~/Documents");
    {
        gchar *expected;

        expected = g_strdup_printf("%s/Documents", home);
        g_assert_cmpstr(result, ==, expected);
        g_free(expected);
    }
    g_free(result);

    result = expand_tilde("/usr/bin");
    g_assert_cmpstr(result, ==, "/usr/bin");
    g_free(result);
}

static void
test_expand_variable_test(void)
{
    const gchar *home;
    gchar *result;

    home = g_getenv("HOME");

    result = expand_variable("$HOME");
    g_assert_cmpstr(result, ==, home);
    g_free(result);

    /* Non-existent variable expands to empty */
    result = expand_variable("$BACON_NONEXISTENT_VAR_12345");
    g_assert_cmpstr(result, ==, "");
    g_free(result);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/parser/tokenize-simple",        test_tokenize_simple);
    g_test_add_func("/parser/tokenize-pipe",           test_tokenize_pipe);
    g_test_add_func("/parser/tokenize-redirect",       test_tokenize_redirect);
    g_test_add_func("/parser/tokenize-and-or",         test_tokenize_and_or);
    g_test_add_func("/parser/tokenize-quotes",         test_tokenize_quotes);
    g_test_add_func("/parser/tokenize-single-quotes",  test_tokenize_single_quotes);
    g_test_add_func("/parser/tokenize-escaped",        test_tokenize_escaped);
    g_test_add_func("/parser/tokenize-background",     test_tokenize_background);
    g_test_add_func("/parser/expand-tilde",            test_expand_tilde_test);
    g_test_add_func("/parser/expand-variable",         test_expand_variable_test);

    return g_test_run();
}

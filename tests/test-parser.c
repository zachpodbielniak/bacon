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
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-shell.h"

/* Exercise the production parser instead of maintaining a second lexer. */
static GPtrArray *
tokenize(const gchar *input)
{
	g_autoptr(BaconParser) parser = bacon_parser_new(NULL);
	return bacon_parser_tokenize(parser, input);
}

/* Expansion tests use the same public entry points as shell callers. */
static gchar *
expand_tilde(const gchar *word)
{
	g_autoptr(BaconParser) parser = bacon_parser_new(NULL);
	return bacon_parser_expand_tilde(parser, word);
}

static gchar *
expand_variable(const gchar *word)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autoptr(BaconParser) parser = bacon_parser_new(shell);
	return bacon_parser_expand_variables(parser, word, bacon_shell_get_environment(shell));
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

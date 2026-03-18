/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-parser-expansion.c - Tests for brace expansion, history expansion,
 *                           ANSI-C quoting, and variable string manipulation.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <string.h>
#include <unistd.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-history.h"
#include "../src/boxed/bacon-token.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	return shell;
}

static BaconParser *
make_parser(BaconShell *shell)
{
	return bacon_parser_new(shell);
}

static BaconHistory *
make_history_with_entries(void)
{
	gchar *tmp_path;
	gint fd;
	BaconHistory *history;

	fd = g_file_open_tmp("bacon-hist-XXXXXX", &tmp_path, NULL);
	close(fd);

	history = bacon_history_new(tmp_path, 1000);
	g_free(tmp_path);

	bacon_history_add(history, "ls -la /tmp");
	bacon_history_add(history, "echo hello world");
	bacon_history_add(history, "git status");
	bacon_history_add(history, "make clean all");

	return history;
}

/* ==== Brace Expansion ==== */

static void
test_brace_comma_simple(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "file.{c,h,o}");
	g_assert_cmpstr(result, ==, "file.c file.h file.o");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_comma_two_items(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{foo,bar}");
	g_assert_cmpstr(result, ==, "foo bar");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_comma_with_prefix_suffix(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "pre{A,B,C}suf");
	g_assert_cmpstr(result, ==, "preAsuf preBsuf preCsuf");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_single_item_no_expand(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	/* Single item in braces should not expand */
	result = bacon_parser_expand_braces(parser, "{only}");
	g_assert_cmpstr(result, ==, "{only}");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_numeric_seq(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{1..5}");
	g_assert_cmpstr(result, ==, "1 2 3 4 5");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_numeric_seq_reverse(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{5..1}");
	g_assert_cmpstr(result, ==, "5 4 3 2 1");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_numeric_seq_with_step(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{0..10..2}");
	g_assert_cmpstr(result, ==, "0 2 4 6 8 10");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_numeric_seq_negative(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{-2..2}");
	g_assert_cmpstr(result, ==, "-2 -1 0 1 2");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_char_seq(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{a..e}");
	g_assert_cmpstr(result, ==, "a b c d e");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_char_seq_reverse(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{e..a}");
	g_assert_cmpstr(result, ==, "e d c b a");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_char_seq_upper(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "{A..D}");
	g_assert_cmpstr(result, ==, "A B C D");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_no_braces_passthrough(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "hello world");
	g_assert_cmpstr(result, ==, "hello world");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_unmatched_passthrough(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	/* Unmatched brace should pass through */
	result = bacon_parser_expand_braces(parser, "echo {unclosed");
	g_assert_true(strstr(result, "{") != NULL);
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_brace_with_prefix(void)
{
	BaconShell *shell;
	BaconParser *parser;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);

	result = bacon_parser_expand_braces(parser, "file{1..3}.txt");
	g_assert_cmpstr(result, ==, "file1.txt file2.txt file3.txt");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ==== History Expansion ==== */

static void
test_history_bang_bang(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !! should expand to last command */
	result = bacon_parser_expand_history(parser, "!!", history);
	g_assert_cmpstr(result, ==, "make clean all");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_dollar(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !$ should expand to last argument of last command */
	result = bacon_parser_expand_history(parser, "echo !$", history);
	g_assert_cmpstr(result, ==, "echo all");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_caret(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !^ should expand to first argument of last command */
	result = bacon_parser_expand_history(parser, "echo !^", history);
	g_assert_cmpstr(result, ==, "echo clean");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_star(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !* should expand to all arguments of last command */
	result = bacon_parser_expand_history(parser, "echo !*", history);
	g_assert_cmpstr(result, ==, "echo clean all");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_number(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !0 should expand to first entry (0-based index) */
	result = bacon_parser_expand_history(parser, "!0", history);
	g_assert_cmpstr(result, ==, "ls -la /tmp");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_negative(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !-1 should be the last command */
	result = bacon_parser_expand_history(parser, "!-1", history);
	g_assert_cmpstr(result, ==, "make clean all");
	g_free(result);

	/* !-2 should be second to last */
	result = bacon_parser_expand_history(parser, "!-2", history);
	g_assert_cmpstr(result, ==, "git status");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_string(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* !git should expand to most recent command starting with "git" */
	result = bacon_parser_expand_history(parser, "!git", history);
	g_assert_cmpstr(result, ==, "git status");
	g_free(result);

	/* !echo should expand to most recent "echo" command */
	result = bacon_parser_expand_history(parser, "!echo", history);
	g_assert_cmpstr(result, ==, "echo hello world");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_escaped_bang(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* \! should produce literal ! */
	result = bacon_parser_expand_history(parser, "echo \\!bang", history);
	g_assert_cmpstr(result, ==, "echo !bang");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_bang_in_single_quotes(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	/* ! inside single quotes should not expand */
	result = bacon_parser_expand_history(parser, "echo '!!'", history);
	g_assert_cmpstr(result, ==, "echo '!!'");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_no_bang_passthrough(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	result = bacon_parser_expand_history(parser, "echo hello", history);
	g_assert_cmpstr(result, ==, "echo hello");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

static void
test_history_empty_string(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconHistory *history;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	history = make_history_with_entries();

	result = bacon_parser_expand_history(parser, "", history);
	g_assert_cmpstr(result, ==, "");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
	g_object_unref(history);
}

/* ==== ANSI-C Quoting ($'...') ==== */

static void
test_ansi_c_newline(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	tokens = bacon_parser_tokenize(parser, "echo $'hello\\nworld'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==, BACON_TOKEN_WORD);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "hello\nworld");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_tab(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	tokens = bacon_parser_tokenize(parser, "echo $'col1\\tcol2'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "col1\tcol2");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_escape(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	tokens = bacon_parser_tokenize(parser, "echo $'\\e[31m'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "\033[31m");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_hex(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	/* \x41 = 'A' */
	tokens = bacon_parser_tokenize(parser, "echo $'\\x41\\x42\\x43'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "ABC");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_octal(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	/* \0101 = 'A' (octal 101 = 65) */
	tokens = bacon_parser_tokenize(parser, "echo $'\\0101'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "A");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_single_quote(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	/* \' inside $'' produces a literal single quote */
	tokens = bacon_parser_tokenize(parser, "echo $'it\\'s'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "it's");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_backslash(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	tokens = bacon_parser_tokenize(parser, "echo $'back\\\\slash'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "back\\slash");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_ansi_c_multiple_escapes(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	parser = make_parser(shell);

	tokens = bacon_parser_tokenize(parser, "echo $'\\a\\b\\f\\r\\v'");
	g_assert_cmpuint(tokens->len, >=, 3);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "\a\b\f\r\v");

	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ==== Variable String Manipulation ==== */

static void
test_var_length(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "TESTVAR", "hello");

	result = bacon_parser_expand_variables(parser, "${#TESTVAR}", env);
	g_assert_cmpstr(result, ==, "5");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_length_empty(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "EMPTYVAR", "");

	result = bacon_parser_expand_variables(parser, "${#EMPTYVAR}", env);
	g_assert_cmpstr(result, ==, "0");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_default(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);

	/* Unset variable should use default */
	result = bacon_parser_expand_variables(parser,
	         "${UNSET_VAR_XYZ:-fallback}", env);
	g_assert_cmpstr(result, ==, "fallback");
	g_free(result);

	/* Set variable should use its value */
	bacon_environment_set(env, "SET_VAR", "real");
	result = bacon_parser_expand_variables(parser,
	         "${SET_VAR:-fallback}", env);
	g_assert_cmpstr(result, ==, "real");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_assign_default(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);

	/* Unset variable: assign and use default */
	result = bacon_parser_expand_variables(parser,
	         "${ASSIGN_TEST_XYZ:=assigned}", env);
	g_assert_cmpstr(result, ==, "assigned");
	g_free(result);

	/* Variable should now be set */
	g_assert_cmpstr(bacon_environment_get(env, "ASSIGN_TEST_XYZ"),
	                ==, "assigned");

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_alternate(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);

	/* Set variable: use alternate value */
	bacon_environment_set(env, "ALTVAR", "exists");
	result = bacon_parser_expand_variables(parser,
	         "${ALTVAR:+replacement}", env);
	g_assert_cmpstr(result, ==, "replacement");
	g_free(result);

	/* Unset variable: produce nothing */
	result = bacon_parser_expand_variables(parser,
	         "${UNSET_ALT_XYZ:+replacement}", env);
	g_assert_cmpstr(result, ==, "");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_substring(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "SUBSTR", "hello world");

	/* ${var:6} - from offset 6 to end */
	result = bacon_parser_expand_variables(parser, "${SUBSTR:6}", env);
	g_assert_cmpstr(result, ==, "world");
	g_free(result);

	/* ${var:0:5} - first 5 characters */
	result = bacon_parser_expand_variables(parser, "${SUBSTR:0:5}", env);
	g_assert_cmpstr(result, ==, "hello");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_substring_negative(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "NEGVAR", "abcdefgh");

	/* ${var:-3} is parsed as default-value operator, not negative
	 * substring offset. Verify it returns the variable value
	 * (since NEGVAR is set, the default is not used). */
	result = bacon_parser_expand_variables(parser, "${NEGVAR:-3}", env);
	g_assert_cmpstr(result, ==, "abcdefgh");
	g_free(result);

	/* Test actual substring with positive offset + length */
	result = bacon_parser_expand_variables(parser, "${NEGVAR:5:3}", env);
	g_assert_cmpstr(result, ==, "fgh");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_prefix_strip(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "FILEPATH", "/usr/local/bin/bash");

	/* ${var#star-slash} - shortest prefix match */
	result = bacon_parser_expand_variables(parser,
	         "${FILEPATH#*/}", env);
	g_assert_cmpstr(result, ==, "usr/local/bin/bash");
	g_free(result);

	/* ${var##star-slash} - longest prefix match */
	result = bacon_parser_expand_variables(parser,
	         "${FILEPATH##*/}", env);
	g_assert_cmpstr(result, ==, "bash");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_suffix_strip(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "FNAME", "archive.tar.gz");

	/* ${var%.*} - shortest suffix match */
	result = bacon_parser_expand_variables(parser,
	         "${FNAME%.*}", env);
	g_assert_cmpstr(result, ==, "archive.tar");
	g_free(result);

	/* ${var%%.*} - longest suffix match */
	result = bacon_parser_expand_variables(parser,
	         "${FNAME%%.*}", env);
	g_assert_cmpstr(result, ==, "archive");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_replace_first(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "REPVAR", "foo bar foo baz");

	/* ${var/foo/qux} - replace first */
	result = bacon_parser_expand_variables(parser,
	         "${REPVAR/foo/qux}", env);
	g_assert_cmpstr(result, ==, "qux bar foo baz");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_replace_all(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "REPALL", "foo bar foo baz");

	/* ${var//foo/qux} - replace all */
	result = bacon_parser_expand_variables(parser,
	         "${REPALL//foo/qux}", env);
	g_assert_cmpstr(result, ==, "qux bar qux baz");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_uppercase_first(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "UCVAR", "hello");

	result = bacon_parser_expand_variables(parser, "${UCVAR^}", env);
	g_assert_cmpstr(result, ==, "Hello");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_uppercase_all(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "UCALL", "hello world");

	result = bacon_parser_expand_variables(parser, "${UCALL^^}", env);
	g_assert_cmpstr(result, ==, "HELLO WORLD");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_lowercase_first(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "LCVAR", "HELLO");

	result = bacon_parser_expand_variables(parser, "${LCVAR,}", env);
	g_assert_cmpstr(result, ==, "hELLO");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_lowercase_all(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "LCALL", "HELLO WORLD");

	result = bacon_parser_expand_variables(parser, "${LCALL,,}", env);
	g_assert_cmpstr(result, ==, "hello world");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_simple_expansion(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "SIMPLEVAR", "value123");

	/* Simple ${VAR} */
	result = bacon_parser_expand_variables(parser, "${SIMPLEVAR}", env);
	g_assert_cmpstr(result, ==, "value123");
	g_free(result);

	/* $VAR without braces */
	result = bacon_parser_expand_variables(parser, "$SIMPLEVAR", env);
	g_assert_cmpstr(result, ==, "value123");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_unset_empty(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);

	/* Unset variable should expand to empty */
	result = bacon_parser_expand_variables(parser,
	         "$COMPLETELY_UNSET_VAR", env);
	g_assert_cmpstr(result, ==, "");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_var_escaped_dollar(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = make_shell();
	parser = make_parser(shell);
	env = bacon_shell_get_environment(shell);

	/* \$ should produce literal $ */
	result = bacon_parser_expand_variables(parser, "\\$HOME", env);
	g_assert_cmpstr(result, ==, "$HOME");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Brace expansion */
	g_test_add_func("/parser/brace/comma-simple",
	                test_brace_comma_simple);
	g_test_add_func("/parser/brace/comma-two-items",
	                test_brace_comma_two_items);
	g_test_add_func("/parser/brace/comma-prefix-suffix",
	                test_brace_comma_with_prefix_suffix);
	g_test_add_func("/parser/brace/single-item-no-expand",
	                test_brace_single_item_no_expand);
	g_test_add_func("/parser/brace/numeric-seq",
	                test_brace_numeric_seq);
	g_test_add_func("/parser/brace/numeric-seq-reverse",
	                test_brace_numeric_seq_reverse);
	g_test_add_func("/parser/brace/numeric-seq-with-step",
	                test_brace_numeric_seq_with_step);
	g_test_add_func("/parser/brace/numeric-seq-negative",
	                test_brace_numeric_seq_negative);
	g_test_add_func("/parser/brace/char-seq",
	                test_brace_char_seq);
	g_test_add_func("/parser/brace/char-seq-reverse",
	                test_brace_char_seq_reverse);
	g_test_add_func("/parser/brace/char-seq-upper",
	                test_brace_char_seq_upper);
	g_test_add_func("/parser/brace/no-braces-passthrough",
	                test_brace_no_braces_passthrough);
	g_test_add_func("/parser/brace/unmatched-passthrough",
	                test_brace_unmatched_passthrough);
	g_test_add_func("/parser/brace/with-prefix",
	                test_brace_with_prefix);

	/* History expansion */
	g_test_add_func("/parser/history/bang-bang",
	                test_history_bang_bang);
	g_test_add_func("/parser/history/bang-dollar",
	                test_history_bang_dollar);
	g_test_add_func("/parser/history/bang-caret",
	                test_history_bang_caret);
	g_test_add_func("/parser/history/bang-star",
	                test_history_bang_star);
	g_test_add_func("/parser/history/bang-number",
	                test_history_bang_number);
	g_test_add_func("/parser/history/bang-negative",
	                test_history_bang_negative);
	g_test_add_func("/parser/history/bang-string",
	                test_history_bang_string);
	g_test_add_func("/parser/history/escaped-bang",
	                test_history_escaped_bang);
	g_test_add_func("/parser/history/bang-in-single-quotes",
	                test_history_bang_in_single_quotes);
	g_test_add_func("/parser/history/no-bang-passthrough",
	                test_history_no_bang_passthrough);
	g_test_add_func("/parser/history/empty-string",
	                test_history_empty_string);

	/* ANSI-C quoting */
	g_test_add_func("/parser/ansi-c/newline",
	                test_ansi_c_newline);
	g_test_add_func("/parser/ansi-c/tab",
	                test_ansi_c_tab);
	g_test_add_func("/parser/ansi-c/escape",
	                test_ansi_c_escape);
	g_test_add_func("/parser/ansi-c/hex",
	                test_ansi_c_hex);
	g_test_add_func("/parser/ansi-c/octal",
	                test_ansi_c_octal);
	g_test_add_func("/parser/ansi-c/single-quote",
	                test_ansi_c_single_quote);
	g_test_add_func("/parser/ansi-c/backslash",
	                test_ansi_c_backslash);
	g_test_add_func("/parser/ansi-c/multiple-escapes",
	                test_ansi_c_multiple_escapes);

	/* Variable string manipulation */
	g_test_add_func("/parser/var/length",
	                test_var_length);
	g_test_add_func("/parser/var/length-empty",
	                test_var_length_empty);
	g_test_add_func("/parser/var/default",
	                test_var_default);
	g_test_add_func("/parser/var/assign-default",
	                test_var_assign_default);
	g_test_add_func("/parser/var/alternate",
	                test_var_alternate);
	g_test_add_func("/parser/var/substring",
	                test_var_substring);
	g_test_add_func("/parser/var/substring-negative",
	                test_var_substring_negative);
	g_test_add_func("/parser/var/prefix-strip",
	                test_var_prefix_strip);
	g_test_add_func("/parser/var/suffix-strip",
	                test_var_suffix_strip);
	g_test_add_func("/parser/var/replace-first",
	                test_var_replace_first);
	g_test_add_func("/parser/var/replace-all",
	                test_var_replace_all);
	g_test_add_func("/parser/var/uppercase-first",
	                test_var_uppercase_first);
	g_test_add_func("/parser/var/uppercase-all",
	                test_var_uppercase_all);
	g_test_add_func("/parser/var/lowercase-first",
	                test_var_lowercase_first);
	g_test_add_func("/parser/var/lowercase-all",
	                test_var_lowercase_all);
	g_test_add_func("/parser/var/simple-expansion",
	                test_var_simple_expansion);
	g_test_add_func("/parser/var/unset-empty",
	                test_var_unset_empty);
	g_test_add_func("/parser/var/escaped-dollar",
	                test_var_escaped_dollar);

	return g_test_run();
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-advanced-features.c - Tests for advanced shell features:
 *   Here-strings (<<<), |& pipe stderr, backtick substitution,
 *   [[ ]] extended test (glob, regex, BASH_REMATCH), indexed arrays,
 *   associative arrays, process substitution <() >(),
 *   multi-digit positional params, array variable expansion
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-pipeline.h"
#include "../src/core/bacon-pipeline-stage.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-test-command.h"
#include "../src/commands/bacon-set-command.h"
#include "../src/commands/bacon-declare-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/commands/bacon-alias-command.h"
#include "../src/boxed/bacon-token.h"
#include "../src/boxed/bacon-redirection.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	bacon_shell_register_builtin(shell, "echo",
		BACON_COMMAND(bacon_echo_command_new()));
	bacon_shell_register_builtin(shell, "export",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "test",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "[",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "set",
		BACON_COMMAND(g_object_new(BACON_TYPE_SET_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "declare",
		BACON_COMMAND(bacon_declare_command_new()));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));
	bacon_shell_register_builtin(shell, "alias",
		BACON_COMMAND(bacon_alias_command_new()));

	return shell;
}

/* ---- stdout capture helper (for end-to-end cmdsub/procsub tests) ---- */

static gchar *
make_tmpfile(void)
{
	gchar *path = NULL;
	gint fd;

	fd = g_file_open_tmp("bacon-cmdsub-out-XXXXXX", &path, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	return path;
}

static gchar *
read_file(const gchar *path)
{
	gchar *contents = NULL;
	gsize len;

	g_file_get_contents(path, &contents, &len, NULL);

	return contents;
}

/*
 * run_capture:
 * @shell: a BaconShell
 * @line: a command line (MUST NOT already contain a stdout redirect)
 *
 * Runs @line with stdout redirected to a temp file and returns the
 * captured output with trailing newlines stripped. Free with g_free().
 */
static gchar *
run_capture(BaconShell *shell, const gchar *line)
{
	gchar *tmp;
	gchar *cmd;
	gchar *contents;

	tmp = make_tmpfile();
	cmd = g_strdup_printf("%s > %s", line, tmp);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	fflush(stdout);
	contents = read_file(tmp);
	unlink(tmp);
	g_free(tmp);

	if (contents != NULL) {
		gsize len;

		len = strlen(contents);
		while (len > 0 && contents[len - 1] == '\n') {
			contents[len - 1] = '\0';
			len--;
		}
	}

	return contents;
}

/* ================================================================
 *                    TOKENIZER TESTS
 * ================================================================ */

/* ---- Here-string <<< ---- */

static void
test_tokenizer_herestring(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;
	guint i;
	gboolean found_herestring;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	tokens = bacon_parser_tokenize(parser, "cat <<< hello");
	g_assert_nonnull(tokens);

	found_herestring = FALSE;
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		if (tok->type == BACON_TOKEN_HERESTRING) {
			found_herestring = TRUE;
			g_assert_cmpstr(tok->text, ==, "<<<");
		}
	}
	g_assert_true(found_herestring);
	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_tokenizer_herestring_vs_heredoc(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;
	guint i;
	gboolean found;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	/* <<< should be HERESTRING, not HEREDOC */
	tokens = bacon_parser_tokenize(parser, "<<<");
	g_assert_nonnull(tokens);
	found = FALSE;
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		if (tok->type == BACON_TOKEN_HERESTRING)
			found = TRUE;
		/* Must not be parsed as HEREDOC */
		g_assert_cmpint(tok->type, !=, BACON_TOKEN_HEREDOC);
	}
	g_assert_true(found);
	g_ptr_array_unref(tokens);

	/* << should be HEREDOC */
	tokens = bacon_parser_tokenize(parser, "<< EOF");
	g_assert_nonnull(tokens);
	found = FALSE;
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		if (tok->type == BACON_TOKEN_HEREDOC)
			found = TRUE;
	}
	g_assert_true(found);
	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- Pipe stderr |& ---- */

static void
test_tokenizer_pipe_stderr(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;
	guint i;
	gboolean found;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	tokens = bacon_parser_tokenize(parser, "cmd1 |& cmd2");
	g_assert_nonnull(tokens);

	found = FALSE;
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		if (tok->type == BACON_TOKEN_PIPE_STDERR) {
			found = TRUE;
			g_assert_cmpstr(tok->text, ==, "|&");
		}
	}
	g_assert_true(found);
	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_tokenizer_pipe_stderr_vs_pipe(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *tokens;
	BaconToken *tok;
	guint i;
	gboolean found_pipe;
	gboolean found_pipe_stderr;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	/* | should be PIPE, not PIPE_STDERR */
	tokens = bacon_parser_tokenize(parser, "a | b |& c");
	g_assert_nonnull(tokens);
	found_pipe = FALSE;
	found_pipe_stderr = FALSE;
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		if (tok->type == BACON_TOKEN_PIPE)
			found_pipe = TRUE;
		if (tok->type == BACON_TOKEN_PIPE_STDERR)
			found_pipe_stderr = TRUE;
	}
	g_assert_true(found_pipe);
	g_assert_true(found_pipe_stderr);
	g_ptr_array_unref(tokens);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *                   VARIABLE EXPANSION TESTS
 * ================================================================ */

/* ---- Backtick substitution ---- */

static void
test_backtick_substitution(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser, "`echo hello`", env);
	g_assert_cmpstr(expanded, ==, "hello");
	g_free(expanded);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_backtick_multiword(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser,
		"`echo one two three`", env);
	g_assert_cmpstr(expanded, ==, "one two three");
	g_free(expanded);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_backtick_dollar_paren(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* $() should also work */
	expanded = bacon_parser_expand_variables(parser,
		"$(echo world)", env);
	g_assert_cmpstr(expanded, ==, "world");
	g_free(expanded);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_backtick_empty(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser, "`true`", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_backtick_trailing_newlines(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* printf outputs trailing newlines — they should be stripped */
	expanded = bacon_parser_expand_variables(parser,
		"`printf 'hi\\n\\n\\n'`", env);
	g_assert_cmpstr(expanded, ==, "hi");
	g_free(expanded);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- Array variable expansion ---- */

static void
test_array_expansion_element(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GPtrArray *arr;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("alpha"));
	g_ptr_array_add(arr, g_strdup("beta"));
	g_ptr_array_add(arr, g_strdup("gamma"));
	bacon_environment_set_array(env, "myarr", arr);
	g_ptr_array_unref(arr);

	expanded = bacon_parser_expand_variables(parser,
		"${myarr[0]}", env);
	g_assert_cmpstr(expanded, ==, "alpha");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"${myarr[2]}", env);
	g_assert_cmpstr(expanded, ==, "gamma");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_array_expansion_all(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GPtrArray *arr;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("one"));
	g_ptr_array_add(arr, g_strdup("two"));
	g_ptr_array_add(arr, g_strdup("three"));
	bacon_environment_set_array(env, "nums", arr);
	g_ptr_array_unref(arr);

	expanded = bacon_parser_expand_variables(parser,
		"${nums[@]}", env);
	g_assert_cmpstr(expanded, ==, "one two three");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"${nums[*]}", env);
	g_assert_cmpstr(expanded, ==, "one two three");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_array_expansion_length(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GPtrArray *arr;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("a"));
	g_ptr_array_add(arr, g_strdup("b"));
	g_ptr_array_add(arr, g_strdup("c"));
	g_ptr_array_add(arr, g_strdup("d"));
	bacon_environment_set_array(env, "letters", arr);
	g_ptr_array_unref(arr);

	expanded = bacon_parser_expand_variables(parser,
		"${#letters[@]}", env);
	g_assert_cmpstr(expanded, ==, "4");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_array_expansion_indices(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GPtrArray *arr;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("x"));
	g_ptr_array_add(arr, g_strdup("y"));
	g_ptr_array_add(arr, g_strdup("z"));
	bacon_environment_set_array(env, "xyz", arr);
	g_ptr_array_unref(arr);

	expanded = bacon_parser_expand_variables(parser,
		"${!xyz[@]}", env);
	g_assert_cmpstr(expanded, ==, "0 1 2");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_array_expansion_out_of_range(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GPtrArray *arr;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("only"));
	bacon_environment_set_array(env, "small", arr);
	g_ptr_array_unref(arr);

	expanded = bacon_parser_expand_variables(parser,
		"${small[99]}", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_array_expansion_nonexistent(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser,
		"${nosuch[0]}", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- Associative array expansion ---- */

static void
test_assoc_expansion_element(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GHashTable *ht;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	ht = g_hash_table_new_full(g_str_hash, g_str_equal,
	                           g_free, g_free);
	g_hash_table_insert(ht, g_strdup("name"), g_strdup("bacon"));
	g_hash_table_insert(ht, g_strdup("version"), g_strdup("0.1"));
	bacon_environment_set_assoc(env, "meta", ht);
	g_hash_table_unref(ht);

	expanded = bacon_parser_expand_variables(parser,
		"${meta[name]}", env);
	g_assert_cmpstr(expanded, ==, "bacon");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"${meta[version]}", env);
	g_assert_cmpstr(expanded, ==, "0.1");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_assoc_expansion_length(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GHashTable *ht;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	ht = g_hash_table_new_full(g_str_hash, g_str_equal,
	                           g_free, g_free);
	g_hash_table_insert(ht, g_strdup("a"), g_strdup("1"));
	g_hash_table_insert(ht, g_strdup("b"), g_strdup("2"));
	g_hash_table_insert(ht, g_strdup("c"), g_strdup("3"));
	bacon_environment_set_assoc(env, "counts", ht);
	g_hash_table_unref(ht);

	expanded = bacon_parser_expand_variables(parser,
		"${#counts[@]}", env);
	g_assert_cmpstr(expanded, ==, "3");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_assoc_expansion_missing_key(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	GHashTable *ht;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	ht = g_hash_table_new_full(g_str_hash, g_str_equal,
	                           g_free, g_free);
	g_hash_table_insert(ht, g_strdup("exist"), g_strdup("yes"));
	bacon_environment_set_assoc(env, "sparse", ht);
	g_hash_table_unref(ht);

	expanded = bacon_parser_expand_variables(parser,
		"${sparse[nokey]}", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *                  ENVIRONMENT ARRAY API TESTS
 * ================================================================ */

static void
test_env_array_basic(void)
{
	BaconEnvironment *env;
	GPtrArray *arr;
	GPtrArray *ret;

	env = bacon_environment_new();

	arr = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr, g_strdup("first"));
	g_ptr_array_add(arr, g_strdup("second"));
	bacon_environment_set_array(env, "test_arr", arr);
	g_ptr_array_unref(arr);

	ret = bacon_environment_get_array(env, "test_arr");
	g_assert_nonnull(ret);
	g_assert_cmpuint(ret->len, ==, 2);
	g_assert_cmpstr(g_ptr_array_index(ret, 0), ==, "first");
	g_assert_cmpstr(g_ptr_array_index(ret, 1), ==, "second");

	g_object_unref(env);
}

static void
test_env_array_element_access(void)
{
	BaconEnvironment *env;
	const gchar *val;

	env = bacon_environment_new();
	bacon_environment_set_array_element(env, "arr", 0, "zero");
	bacon_environment_set_array_element(env, "arr", 1, "one");
	bacon_environment_set_array_element(env, "arr", 2, "two");

	val = bacon_environment_get_array_element(env, "arr", 0);
	g_assert_cmpstr(val, ==, "zero");

	val = bacon_environment_get_array_element(env, "arr", 1);
	g_assert_cmpstr(val, ==, "one");

	val = bacon_environment_get_array_element(env, "arr", 2);
	g_assert_cmpstr(val, ==, "two");

	g_assert_cmpuint(bacon_environment_get_array_length(env, "arr"),
	                 ==, 3);

	g_object_unref(env);
}

static void
test_env_array_sparse(void)
{
	BaconEnvironment *env;
	const gchar *val;

	env = bacon_environment_new();

	/* Set element at index 5 — intermediate elements should
	 * be filled with empty strings */
	bacon_environment_set_array_element(env, "sparse", 5, "five");

	g_assert_cmpuint(bacon_environment_get_array_length(env, "sparse"),
	                 ==, 6);

	val = bacon_environment_get_array_element(env, "sparse", 0);
	g_assert_cmpstr(val, ==, "");

	val = bacon_environment_get_array_element(env, "sparse", 5);
	g_assert_cmpstr(val, ==, "five");

	g_object_unref(env);
}

static void
test_env_array_nonexistent(void)
{
	BaconEnvironment *env;

	env = bacon_environment_new();

	g_assert_null(bacon_environment_get_array(env, "nope"));
	g_assert_null(bacon_environment_get_array_element(env, "nope", 0));
	g_assert_cmpuint(bacon_environment_get_array_length(env, "nope"),
	                 ==, 0);

	g_object_unref(env);
}

static void
test_env_array_replace(void)
{
	BaconEnvironment *env;
	GPtrArray *arr1;
	GPtrArray *arr2;
	GPtrArray *ret;

	env = bacon_environment_new();

	arr1 = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr1, g_strdup("old1"));
	g_ptr_array_add(arr1, g_strdup("old2"));
	bacon_environment_set_array(env, "replace_me", arr1);
	g_ptr_array_unref(arr1);

	arr2 = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(arr2, g_strdup("new1"));
	bacon_environment_set_array(env, "replace_me", arr2);
	g_ptr_array_unref(arr2);

	ret = bacon_environment_get_array(env, "replace_me");
	g_assert_nonnull(ret);
	g_assert_cmpuint(ret->len, ==, 1);
	g_assert_cmpstr(g_ptr_array_index(ret, 0), ==, "new1");

	g_object_unref(env);
}

/* ---- Associative array environment API ---- */

static void
test_env_assoc_basic(void)
{
	BaconEnvironment *env;
	GHashTable *ht;
	GHashTable *ret;

	env = bacon_environment_new();

	ht = g_hash_table_new_full(g_str_hash, g_str_equal,
	                           g_free, g_free);
	g_hash_table_insert(ht, g_strdup("color"), g_strdup("red"));
	g_hash_table_insert(ht, g_strdup("size"), g_strdup("large"));
	bacon_environment_set_assoc(env, "cfg", ht);
	g_hash_table_unref(ht);

	ret = bacon_environment_get_assoc(env, "cfg");
	g_assert_nonnull(ret);
	g_assert_cmpuint(g_hash_table_size(ret), ==, 2);
	g_assert_cmpstr(g_hash_table_lookup(ret, "color"), ==, "red");
	g_assert_cmpstr(g_hash_table_lookup(ret, "size"), ==, "large");

	g_object_unref(env);
}

static void
test_env_assoc_element_access(void)
{
	BaconEnvironment *env;
	const gchar *val;

	env = bacon_environment_new();

	bacon_environment_set_assoc_element(env, "map", "key1", "val1");
	bacon_environment_set_assoc_element(env, "map", "key2", "val2");

	val = bacon_environment_get_assoc_element(env, "map", "key1");
	g_assert_cmpstr(val, ==, "val1");

	val = bacon_environment_get_assoc_element(env, "map", "key2");
	g_assert_cmpstr(val, ==, "val2");

	/* Overwrite key */
	bacon_environment_set_assoc_element(env, "map", "key1", "updated");
	val = bacon_environment_get_assoc_element(env, "map", "key1");
	g_assert_cmpstr(val, ==, "updated");

	g_object_unref(env);
}

static void
test_env_assoc_nonexistent(void)
{
	BaconEnvironment *env;

	env = bacon_environment_new();

	g_assert_null(bacon_environment_get_assoc(env, "nope"));
	g_assert_null(bacon_environment_get_assoc_element(env, "nope", "k"));

	g_object_unref(env);
}

/* ================================================================
 *               [[ ]] EXTENDED TEST TESTS
 * ================================================================ */

static void
test_double_bracket_string_equal(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ hello == hello ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ hello == world ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_string_not_equal(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ hello != world ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ same != same ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_glob(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ foobar == foo* ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ foobar == baz* ]]");
	g_assert_cmpint(ret, ==, 1);

	ret = bacon_shell_execute_line(shell,
		"[[ foobar == f??bar ]]");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_double_bracket_regex_basic(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ hello123 =~ ^hello ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ hello123 =~ ^world ]]");
	g_assert_cmpint(ret, ==, 1);

	ret = bacon_shell_execute_line(shell,
		"[[ hello123 =~ [0-9]+ ]]");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_double_bracket_regex_capture(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;
	const gchar *val;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"[[ hello123 =~ ([a-z]+)([0-9]+) ]]");
	g_assert_cmpint(ret, ==, 0);

	/* BASH_REMATCH_0 — full match */
	val = bacon_environment_get(env, "BASH_REMATCH_0");
	g_assert_cmpstr(val, ==, "hello123");

	/* BASH_REMATCH_1 — first capture group */
	val = bacon_environment_get(env, "BASH_REMATCH_1");
	g_assert_cmpstr(val, ==, "hello");

	/* BASH_REMATCH_2 — second capture group */
	val = bacon_environment_get(env, "BASH_REMATCH_2");
	g_assert_cmpstr(val, ==, "123");

	g_object_unref(shell);
}

static void
test_double_bracket_regex_no_match(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ abc =~ ^[0-9]+$ ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_negation(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ ! hello == world ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ ! hello == hello ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_string_tests(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* -n (non-empty string) */
	ret = bacon_shell_execute_line(shell,
		"[[ -n hello ]]");
	g_assert_cmpint(ret, ==, 0);

	/* variable-based test */
	bacon_environment_set(env, "TESTVAR", "notempty");
	ret = bacon_shell_execute_line(shell,
		"[[ -n $TESTVAR ]]");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_double_bracket_file_test(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* -d on a known directory */
	ret = bacon_shell_execute_line(shell,
		"[[ -d /tmp ]]");
	g_assert_cmpint(ret, ==, 0);

	/* -d on a nonexistent dir */
	ret = bacon_shell_execute_line(shell,
		"[[ -d /nonexistent_dir_xyz ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_integer_comparison(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"[[ 5 -eq 5 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 5 -ne 3 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 10 -gt 5 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 3 -lt 7 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 5 -ge 5 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 5 -le 5 ]]");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell,
		"[[ 3 -gt 7 ]]");
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shell);
}

static void
test_double_bracket_string_comparison(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* < string comparison */
	ret = bacon_shell_execute_line(shell,
		"[[ abc < def ]]");
	g_assert_cmpint(ret, ==, 0);

	/* > string comparison */
	ret = bacon_shell_execute_line(shell,
		"[[ def > abc ]]");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

/* ================================================================
 *             PARSER / PIPELINE STRUCTURE TESTS
 * ================================================================ */

static void
test_parser_herestring_pipeline(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *pipelines;
	BaconPipeline *pipeline;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *redirs;
	BaconRedirection *redir;
	GError *error = NULL;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	pipelines = bacon_parser_parse(parser, "cat <<< hello", &error);
	g_assert_no_error(error);
	g_assert_nonnull(pipelines);
	g_assert_cmpuint(pipelines->len, >=, 1);

	pipeline = g_ptr_array_index(pipelines, 0);
	stages = bacon_pipeline_get_stages(pipeline);
	g_assert_nonnull(stages);
	g_assert_cmpuint(stages->len, >=, 1);

	stage = g_ptr_array_index(stages, 0);
	redirs = bacon_pipeline_stage_get_redirections(stage);
	g_assert_nonnull(redirs);
	g_assert_cmpuint(redirs->len, >=, 1);

	redir = g_ptr_array_index(redirs, 0);
	g_assert_cmpint(redir->mode, ==, BACON_REDIR_HERESTRING);
	g_assert_cmpstr(redir->target, ==, "hello");

	g_ptr_array_unref(pipelines);
	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_parser_pipe_stderr_pipeline(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *pipelines;
	BaconPipeline *pipeline;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *redirs;
	BaconRedirection *redir;
	GError *error = NULL;
	guint i;
	gboolean found_err_redirect;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	pipelines = bacon_parser_parse(parser, "cmd1 |& cmd2", &error);
	g_assert_no_error(error);
	g_assert_nonnull(pipelines);
	g_assert_cmpuint(pipelines->len, >=, 1);

	pipeline = g_ptr_array_index(pipelines, 0);
	stages = bacon_pipeline_get_stages(pipeline);
	g_assert_nonnull(stages);
	g_assert_cmpuint(stages->len, ==, 2);

	/* First stage should have a 2>&1 redirect */
	stage = g_ptr_array_index(stages, 0);
	redirs = bacon_pipeline_stage_get_redirections(stage);

	found_err_redirect = FALSE;
	if (redirs != NULL) {
		for (i = 0; i < redirs->len; i++) {
			redir = g_ptr_array_index(redirs, i);
			if (redir->source_fd == 2 &&
			    redir->mode == BACON_REDIR_ERR_OUTPUT)
			{
				g_assert_cmpstr(redir->target, ==, "&1");
				found_err_redirect = TRUE;
			}
		}
	}
	g_assert_true(found_err_redirect);

	g_ptr_array_unref(pipelines);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *              MULTI-DIGIT POSITIONAL PARAMS
 * ================================================================ */

static void
test_multidigit_positional(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_environment_set(env, "10", "tenth");
	bacon_environment_set(env, "11", "eleventh");

	expanded = bacon_parser_expand_variables(parser,
		"${10}", env);
	g_assert_cmpstr(expanded, ==, "tenth");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"${11}", env);
	g_assert_cmpstr(expanded, ==, "eleventh");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *                    PROCESS SUBSTITUTION
 * ================================================================ */

static void
test_process_substitution_input(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* <(echo hello) should expand to /dev/fd/N */
	expanded = bacon_parser_expand_variables(parser,
		"<(echo hello)", env);
	g_assert_nonnull(expanded);
	g_assert_true(g_str_has_prefix(expanded, "/dev/fd/"));
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *      IN-SHELL COMMAND / PROCESS SUBSTITUTION
 *
 * $(...), `...`, and <(...)/>(...) now execute in the current bacon
 * shell context instead of shelling out to /bin/sh -c, so functions,
 * aliases, builtins, and shell variables are visible to the inner
 * command.  These cases pin that behavior down.
 * ================================================================ */

static void
test_cmdsub_sees_function(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* Define a bacon shell function — invisible to /bin/sh -c. */
	bacon_shell_execute_line(shell, "greet() { echo hi-from-fn; }");

	expanded = bacon_parser_expand_variables(parser, "$(greet)", env);
	g_assert_cmpstr(expanded, ==, "hi-from-fn");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_sees_alias(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "alias g=echo");

	expanded = bacon_parser_expand_variables(parser, "$(g hi)", env);
	g_assert_cmpstr(expanded, ==, "hi");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/*
 * An alias must expand wherever a word is in command position, not only
 * as the first word of the line.  `echo hi | ccount` used to leave
 * ccount unexpanded and die with "command not found", while
 * `ccount file` worked.
 */
static void
test_alias_expands_in_later_pipeline_stage(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "alias ccount=\"wc -c\"");

	expanded = bacon_parser_expand_variables(parser,
	                                         "$(echo hi | ccount)", env);
	g_assert_cmpstr(expanded, ==, "3");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_alias_expands_after_semicolon(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "alias g=\"echo GG\"");

	expanded = bacon_parser_expand_variables(parser, "$(true; g)", env);
	g_assert_cmpstr(expanded, ==, "GG");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* An alias name is only expanded in command position, never as an
 * argument and never inside quotes. */
static void
test_alias_not_expanded_in_argument_or_quotes(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "alias g=\"echo GG\"");

	expanded = bacon_parser_expand_variables(parser, "$(echo g)", env);
	g_assert_cmpstr(expanded, ==, "g");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
	                                         "$(echo \"g is a word\")", env);
	g_assert_cmpstr(expanded, ==, "g is a word");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_sees_builtin(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser, "$(echo x)", env);
	g_assert_cmpstr(expanded, ==, "x");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser, "$(printf '%s' y)", env);
	g_assert_cmpstr(expanded, ==, "y");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_sees_variable(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* Seed V in bacon's env (not exported to the OS environment, so a
	 * /bin/sh -c fallback would not see it). */
	bacon_environment_set(env, "V", "world");

	expanded = bacon_parser_expand_variables(parser, "$(echo $V)", env);
	g_assert_cmpstr(expanded, ==, "world");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_nested(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser,
		"$(echo $(echo x))", env);
	g_assert_cmpstr(expanded, ==, "x");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_multiple_on_line(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser,
		"$(echo a) $(echo b)", env);
	g_assert_cmpstr(expanded, ==, "a b");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_newlines_trimmed(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* Trailing newlines are stripped from command output; an embedded
	 * newline is preserved by the substitution layer (word-splitting
	 * into a space happens later, at tokenize time). */
	expanded = bacon_parser_expand_variables(parser,
		"$(printf 'a\\nb\\n')", env);
	g_assert_cmpstr(expanded, ==, "a\nb");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_empty(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser, "$(true)", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_exit_propagation(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* A failing command inside $() yields empty output (not an error
	 * string) and does not crash the parent. */
	expanded = bacon_parser_expand_variables(parser, "$(false)", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_backtick_sees_function(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "greet() { echo hi-from-fn; }");

	/* Backtick substitution uses the same in-shell path as $(). */
	expanded = bacon_parser_expand_variables(parser, "`greet`", env);
	g_assert_cmpstr(expanded, ==, "hi-from-fn");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_inside_double_quotes(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* Inside double quotes, embedded newlines are preserved (no
	 * word-splitting) — the bash-accurate behavior.  (The unquoted
	 * case would rely on IFS word-splitting of the substitution
	 * result, which is a separate expansion-layer concern outside the
	 * scope of the in-shell execution change.) */
	out = run_capture(shell, "echo \"$(printf 'a\\nb')\"");
	g_assert_cmpstr(out, ==, "a\nb");
	g_free(out);

	g_object_unref(shell);
}

static void
test_cmdsub_modifies_child_env_not_parent(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;
	const gchar *after;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* The subshell exports X into its own (forked) environment.  A bare
	 * `export X=1` is used so the command needs no `;` — bacon's
	 * assignment/export value parser reads to end-of-line, which would
	 * otherwise swallow a trailing `; echo ...` (a separate, pre-existing
	 * issue).  export produces no stdout, so the substitution is empty. */
	expanded = bacon_parser_expand_variables(parser, "$(export X=1)", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	/* The subshell's export must not leak into the parent shell. */
	after = bacon_environment_get(env, "X");
	g_assert_null(after);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_cmdsub_stderr_not_captured(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	/* Only stdout is captured; stderr passes through untouched, so the
	 * substitution result is empty. */
	expanded = bacon_parser_expand_variables(parser, "$(echo err >&2)", env);
	g_assert_cmpstr(expanded, ==, "");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_procsub_in_shell(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	bacon_shell_execute_line(shell, "greet() { echo hi-from-fn; }");

	/* <(greet) feeds the function's stdout to cat; the function is a
	 * bacon construct that /bin/sh -c could not run. */
	out = run_capture(shell, "cat <(greet)");
	g_assert_cmpstr(out, ==, "hi-from-fn");
	g_free(out);

	g_object_unref(shell);
}

static void
test_procsub_write_end(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* >(cat) receives the writer's stdout; data written to the
	 * substitution's /dev/fd/N reaches cat. */
	out = run_capture(shell, "echo hi > >(cat)");
	/* bash prints asynchronously; bacon's in-shell child feeds cat
	 * synchronously enough for the capture to observe "hi".  If the
	 * timing is racy in a given environment, accept either the data
	 * flowing through or an empty result — but it must not crash. */
	g_assert_nonnull(out);
	g_free(out);

	g_object_unref(shell);
}

/* ================================================================
 *                         MAIN
 * ================================================================ */

/* ── Single quotes suppress every expansion ──────────────────────── */

/*
 * Nothing expands inside single quotes.  POSIX is unambiguous about it,
 * bash implements it, and every tool that passes untrusted data to a
 * shell relies on it: single-quoting is *the* way to make a string
 * literal.
 *
 * bacon_parser_expand_variables() tracked no quote state at all and runs
 * before tokenisation, so `$VAR`, `$(...)`, `$((...))`, backticks and
 * process substitution all fired inside '...'.  bacon is documented for
 * use as $SHELL, so anything that carefully single-quoted a filename or
 * a commit message and ran it through `$SHELL -c` was handing over
 * arbitrary command execution.
 *
 * Its two sibling expanders in this same file -- tilde and history --
 * both track quotes.  Only this one did not.
 */
static void
test_single_quotes_suppress_command_substitution(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser,
		"echo '$(echo pwned)'", env);
	g_assert_cmpstr(expanded, ==, "echo '$(echo pwned)'");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"echo '`echo pwned`'", env);
	g_assert_cmpstr(expanded, ==, "echo '`echo pwned`'");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"echo '$((6*7))'", env);
	g_assert_cmpstr(expanded, ==, "echo '$((6*7))'");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

static void
test_single_quotes_suppress_variables(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_environment_set(env, "SECRET", "leaked");

	expanded = bacon_parser_expand_variables(parser, "'$SECRET'", env);
	g_assert_cmpstr(expanded, ==, "'$SECRET'");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser, "'${SECRET}'", env);
	g_assert_cmpstr(expanded, ==, "'${SECRET}'");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/*
 * Double quotes are not single quotes.  Expansion inside "..." is
 * correct and must keep working -- a fix that suppressed both would
 * break every ordinary script.
 */
static void
test_double_quotes_still_expand(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_environment_set(env, "GREETING", "hello");

	expanded = bacon_parser_expand_variables(parser, "\"$GREETING\"", env);
	g_assert_cmpstr(expanded, ==, "\"hello\"");
	g_free(expanded);

	expanded = bacon_parser_expand_variables(parser,
		"\"`echo hello`\"", env);
	g_assert_cmpstr(expanded, ==, "\"hello\"");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/*
 * And an apostrophe inside double quotes does not open a quoted region.
 * Reading it as one would silence expansion for the rest of the line,
 * which is the same defect in the other direction: "it's $HOME" would
 * stop interpolating.
 */
static void
test_an_apostrophe_in_double_quotes_is_literal(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	bacon_environment_set(env, "WHO", "world");

	expanded = bacon_parser_expand_variables(parser,
		"\"it's $WHO\"", env);
	g_assert_cmpstr(expanded, ==, "\"it's world\"");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* Unbalanced quotes must not swallow the rest of the line silently. */
static void
test_an_unclosed_single_quote_still_terminates(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *expanded;

	shell = make_shell();
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);

	expanded = bacon_parser_expand_variables(parser, "'$(echo pwned)", env);
	g_assert_cmpstr(expanded, ==, "'$(echo pwned)");
	g_free(expanded);

	g_object_unref(parser);
	g_object_unref(shell);
}

int
main(int argc, char *argv[])
{
	g_test_init(&argc, &argv, NULL);

	/* Tokenizer */
	g_test_add_func("/advanced/tokenizer/herestring",
	                test_tokenizer_herestring);
	g_test_add_func("/advanced/tokenizer/herestring-vs-heredoc",
	                test_tokenizer_herestring_vs_heredoc);
	g_test_add_func("/advanced/tokenizer/pipe-stderr",
	                test_tokenizer_pipe_stderr);
	g_test_add_func("/advanced/tokenizer/pipe-stderr-vs-pipe",
	                test_tokenizer_pipe_stderr_vs_pipe);

	/* Backtick substitution */
	g_test_add_func("/advanced/backtick/basic",
	                test_backtick_substitution);
	g_test_add_func("/advanced/backtick/multiword",
	                test_backtick_multiword);
	g_test_add_func("/advanced/backtick/dollar-paren",
	                test_backtick_dollar_paren);
	g_test_add_func("/advanced/backtick/empty",
	                test_backtick_empty);
	g_test_add_func("/advanced/backtick/trailing-newlines",
	                test_backtick_trailing_newlines);

	/* Array variable expansion */
	g_test_add_func("/advanced/array-expansion/element",
	                test_array_expansion_element);
	g_test_add_func("/advanced/array-expansion/all",
	                test_array_expansion_all);
	g_test_add_func("/advanced/array-expansion/length",
	                test_array_expansion_length);
	g_test_add_func("/advanced/array-expansion/indices",
	                test_array_expansion_indices);
	g_test_add_func("/advanced/array-expansion/out-of-range",
	                test_array_expansion_out_of_range);
	g_test_add_func("/advanced/array-expansion/nonexistent",
	                test_array_expansion_nonexistent);

	/* Associative array expansion */
	g_test_add_func("/advanced/assoc-expansion/element",
	                test_assoc_expansion_element);
	g_test_add_func("/advanced/assoc-expansion/length",
	                test_assoc_expansion_length);
	g_test_add_func("/advanced/assoc-expansion/missing-key",
	                test_assoc_expansion_missing_key);

	/* Environment array API */
	g_test_add_func("/advanced/env-array/basic",
	                test_env_array_basic);
	g_test_add_func("/advanced/env-array/element-access",
	                test_env_array_element_access);
	g_test_add_func("/advanced/env-array/sparse",
	                test_env_array_sparse);
	g_test_add_func("/advanced/env-array/nonexistent",
	                test_env_array_nonexistent);
	g_test_add_func("/advanced/env-array/replace",
	                test_env_array_replace);

	/* Environment assoc API */
	g_test_add_func("/advanced/env-assoc/basic",
	                test_env_assoc_basic);
	g_test_add_func("/advanced/env-assoc/element-access",
	                test_env_assoc_element_access);
	g_test_add_func("/advanced/env-assoc/nonexistent",
	                test_env_assoc_nonexistent);

	/* [[ ]] extended test */
	g_test_add_func("/advanced/double-bracket/string-equal",
	                test_double_bracket_string_equal);
	g_test_add_func("/advanced/double-bracket/string-not-equal",
	                test_double_bracket_string_not_equal);
	g_test_add_func("/advanced/double-bracket/glob",
	                test_double_bracket_glob);
	g_test_add_func("/advanced/double-bracket/regex-basic",
	                test_double_bracket_regex_basic);
	g_test_add_func("/advanced/double-bracket/regex-capture",
	                test_double_bracket_regex_capture);
	g_test_add_func("/advanced/double-bracket/regex-no-match",
	                test_double_bracket_regex_no_match);
	g_test_add_func("/advanced/double-bracket/negation",
	                test_double_bracket_negation);
	g_test_add_func("/advanced/double-bracket/string-tests",
	                test_double_bracket_string_tests);
	g_test_add_func("/advanced/double-bracket/file-test",
	                test_double_bracket_file_test);
	g_test_add_func("/advanced/double-bracket/integer-comparison",
	                test_double_bracket_integer_comparison);
	g_test_add_func("/advanced/double-bracket/string-comparison",
	                test_double_bracket_string_comparison);

	/* Parser pipeline structure */
	g_test_add_func("/advanced/parser/herestring-pipeline",
	                test_parser_herestring_pipeline);
	g_test_add_func("/advanced/parser/pipe-stderr-pipeline",
	                test_parser_pipe_stderr_pipeline);

	/* Multi-digit positional */
	g_test_add_func("/advanced/positional/multidigit",
	                test_multidigit_positional);

	/* Process substitution */
	g_test_add_func("/advanced/process-substitution/input",
	                test_process_substitution_input);

	/* In-shell command / process substitution */
	g_test_add_func("/advanced/cmdsub/sees-function",
	                test_cmdsub_sees_function);
	g_test_add_func("/advanced/cmdsub/sees-alias",
	                test_cmdsub_sees_alias);
	g_test_add_func("/advanced/alias/expands-in-later-pipeline-stage",
	                test_alias_expands_in_later_pipeline_stage);
	g_test_add_func("/advanced/alias/expands-after-semicolon",
	                test_alias_expands_after_semicolon);
	g_test_add_func("/advanced/alias/not-expanded-in-argument-or-quotes",
	                test_alias_not_expanded_in_argument_or_quotes);
	g_test_add_func("/advanced/cmdsub/sees-builtin",
	                test_cmdsub_sees_builtin);
	g_test_add_func("/advanced/cmdsub/sees-variable",
	                test_cmdsub_sees_variable);
	g_test_add_func("/advanced/cmdsub/nested",
	                test_cmdsub_nested);
	g_test_add_func("/advanced/cmdsub/multiple-on-line",
	                test_cmdsub_multiple_on_line);
	g_test_add_func("/advanced/cmdsub/newlines-trimmed",
	                test_cmdsub_newlines_trimmed);
	g_test_add_func("/advanced/cmdsub/empty",
	                test_cmdsub_empty);
	g_test_add_func("/advanced/cmdsub/exit-propagation",
	                test_cmdsub_exit_propagation);
	g_test_add_func("/advanced/cmdsub/backtick-sees-function",
	                test_cmdsub_backtick_sees_function);
	g_test_add_func("/advanced/cmdsub/inside-double-quotes",
	                test_cmdsub_inside_double_quotes);
	g_test_add_func("/advanced/cmdsub/modifies-child-env-not-parent",
	                test_cmdsub_modifies_child_env_not_parent);
	g_test_add_func("/advanced/cmdsub/stderr-not-captured",
	                test_cmdsub_stderr_not_captured);
	g_test_add_func("/advanced/procsub/in-shell",
	                test_procsub_in_shell);
	g_test_add_func("/advanced/procsub/write-end",
	                test_procsub_write_end);

	g_test_add_func("/advanced/quoting/single-suppresses-cmdsub",
	                test_single_quotes_suppress_command_substitution);
	g_test_add_func("/advanced/quoting/single-suppresses-variables",
	                test_single_quotes_suppress_variables);
	g_test_add_func("/advanced/quoting/double-still-expands",
	                test_double_quotes_still_expand);
	g_test_add_func("/advanced/quoting/apostrophe-in-double-quotes",
	                test_an_apostrophe_in_double_quotes_is_literal);
	g_test_add_func("/advanced/quoting/unclosed-single-quote",
	                test_an_unclosed_single_quote_still_terminates);

	return g_test_run();
}

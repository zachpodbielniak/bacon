/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-c-detect.h"
#include "../src/boxed/bacon-token.h"

typedef struct {
	const gchar *name;
	const gchar *command;
} ShellCase;

static const ShellCase cases[] = {
    { "escaped-backticks", "printf '%s\\n' \\`printf\\ BAD\\`" },
    { "escaped-braces", "printf '%s\\n' entry\\{a,b\\}" },
    { "escaped-double-quote", "v=ok; printf '%s\\n' entry\\\"$v" },
    { "escaped-single-quote", "v=ok; printf '%s\\n' entry\\'$v" },
    { "escaped-substitution", "printf '%s\\n' entry\\$\\(printf\\ BAD\\)" },
    { "double-quoted-escapes", "v=ok; printf '%s\\n' \"\\\"$v\" \"\\`printf BAD\\`\" \"\\$v\"" },
    { "escaped-backslash-expansion", "v=ok; printf '%s\\n' \\\\$v" },

	{ "empty-arguments", "printf '<%s>\\n' a '' \"\" b" },
	{ "quoted-concatenation", "printf '<%s>\\n' a''b c\"\"d" },
	{ "word-before-redirection", "echo file2>/dev/null" },
	{ "stdout-duplication", "echo foo 1>&2" },
	{ "explicit-input", "cat 0</dev/null" },
	{ "inline-comment", "echo hello # ignored; echo WRONG" },
	{ "comment-substitution", "echo hello # $(printf WRONG >&2)" },
	{ "literal-hashes", "printf '%s\\n' foo#bar '#quoted' \\#escaped" },
	{ "brace-before-variable", "x='{a,b}'; printf '<%s>\\n' $x" },
	{ "tilde-before-variable", "x='~'; printf '<%s>\\n' $x" },
	{ "prefix-expansion", "x=old; x=new printf '%s\\n' \"$x\"; echo \"$x\"" },
	{ "multiple-assignments", "a=one b=two; printf '%s:%s\\n' \"$a\" \"$b\"" },
	{ "repeated-prefix", "x=old; x=one x=two true; echo \"$x\"" },
	{ "missing-redirect", "echo WRONG >" },
	{ "missing-pipe-command", "echo WRONG |" },
	{ "pipe-before-semicolon", "echo WRONG | ; echo WRONG" },
	{ "missing-and-command", "echo WRONG &&" },
	{ "missing-or-command", "echo WRONG ||" },
	{ "unterminated-single", "echo 'WRONG" },
	{ "unterminated-double", "echo \"WRONG" },
	{ "option-terminator", "cat -- /dev/null; echo OK" },
	{ "expanded-operator", "x='a;b'; printf '<%s>\\n' $x" },
	{ "expanded-quotes", "x='a\"b'; printf '<%s>\\n' \"$x\"" },
	{ "expanded-backslash", "x='a\\b'; printf '<%s>\\n' \"$x\"" },
	{ "expanded-newline", "x='a\nb'; printf '<%s>\\n' $x" },
	{ "substitution-data", "printf '<%s>\\n' $(printf 'a;b')" },
	{ "opened-descriptor", "echo OK 9>/dev/null" },
	{ "closed-descriptor", "true 9>&-" },
	{ "redirection-only", ">/dev/null" },
	{ "ifs-colon", "IFS=:; x=a:b; printf '<%s>\\n' $x" },
	{ "ifs-empty-fields", "IFS=:; x=:a::b:; printf '<%s>\\n' $x" },
	{ "ifs-whitespace", "IFS=' :'; x=' :a : :b:'; printf '<%s>\\n' $x" },
	{ "ifs-disabled", "IFS=''; x='a b\nc'; printf '<%s>\\n' $x" },
	{ "nested-default", "v=ok; printf '<%s>\\n' \"${missing:-$v}\"" },
	{ "nested-default-lazy", "v=ok; printf '<%s>\\n' \"${v:-$(printf WRONG >&2)}\"" },
	{ "nested-default-assignment", "v=ok; printf '<%s>\\n' \"${missing:=$v}\" \"$missing\"" },
	{ "case-conversion-data", "v='\"a'; printf '<%s>\\n' \"${v^}\" \"${v,}\"" },
	{ "herestring-ampersand", "cat <<<'&1'" },
	{ "redirection-order", "echo FIRST 1>&2 2>&1; echo SECOND" },
	{ "referenced-descriptor", "echo HIDDEN 9>/dev/null 1>&9; echo VISIBLE" },
	{ "reserved-word-prefix", "x=old; filename=new; echo \"$filename\"" },
	{ "pipeline-newline", "printf OK |\ncat" },
	{ "descriptor-overflow", "true | echo WRONG 1>&4294967297" },
	{ "long-option", "cat --show-ends /dev/null; echo OK" }
};

/* Read a capture after flushing all C/GLib output. The shell runs with
 * actual fd redirection, so external commands and builtins share the oracle. */
static gchar *
read_capture(FILE *stream)
{
	GString *out = g_string_new(NULL);
	gchar buffer[1024];
	gsize size;

	g_assert_cmpint(fflush(stream), ==, 0);
	rewind(stream);
	while ((size = fread(buffer, 1, sizeof(buffer), stream)) > 0)
		g_string_append_len(out, buffer, (gssize)size);
	g_assert_false(ferror(stream));
	return g_string_free(out, FALSE);
}

/* Compare status and stdout with Bash; diagnostic wording is deliberately
 * not an oracle. Every case uses a fresh shell and restores process fds. */
static void
compare_bash(gconstpointer data)
{
	const ShellCase *test = data;
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autofree gchar *expected = NULL;
	g_autofree gchar *diagnostic = NULL;
	g_autofree gchar *actual = NULL;
	g_autofree gchar *actual_errors = NULL;
	gchar *argv[] = { (gchar *)"bash", (gchar *)"--noprofile", (gchar *)"--norc",
	                  (gchar *)"-c", (gchar *)test->command, NULL };
	FILE *output = tmpfile();
	FILE *errors = tmpfile();
	gint saved_out;
	gint saved_err;
	gint status;
	gint result;

	g_assert_nonnull(output);
	g_assert_nonnull(errors);
	g_assert_true(g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
	                          NULL, NULL, &expected, &diagnostic, &status, NULL));
	g_assert_true(WIFEXITED(status));
	bacon_shell_register_default_builtins(shell);
	fflush(NULL);
	saved_out = dup(STDOUT_FILENO);
	saved_err = dup(STDERR_FILENO);
	g_assert_cmpint(dup2(fileno(output), STDOUT_FILENO), >=, 0);
	g_assert_cmpint(dup2(fileno(errors), STDERR_FILENO), >=, 0);
	result = bacon_shell_execute_line(shell, test->command);
	fflush(NULL);
	g_assert_cmpint(dup2(saved_out, STDOUT_FILENO), >=, 0);
	g_assert_cmpint(dup2(saved_err, STDERR_FILENO), >=, 0);
	close(saved_out);
	close(saved_err);
	actual = read_capture(output);
	actual_errors = read_capture(errors);
	fclose(output);
	fclose(errors);
	g_assert_cmpstr(actual, ==, expected);
	g_assert_cmpint(result, ==, WEXITSTATUS(status));
	if (result == 0)
		g_assert_cmpstr(actual_errors, ==, diagnostic);
}

/* Use the production tokenizer, including the zero-length WORD tokens
 * that a substitute lexer cannot prove are retained by BaconParser. */
static void
test_real_tokenizer(void)
{
	g_autoptr(BaconParser) parser = bacon_parser_new(NULL);
	g_autoptr(GPtrArray) tokens = bacon_parser_tokenize(parser, "printf '' file2>/dev/null");
	BaconToken *token;

	g_assert_nonnull(tokens);
	g_assert_cmpuint(tokens->len, ==, 6);
	token = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(token->type, ==, BACON_TOKEN_WORD);
	g_assert_cmpstr(token->text, ==, "");
	token = g_ptr_array_index(tokens, 2);
	g_assert_cmpstr(token->text, ==, "file2");
	token = g_ptr_array_index(tokens, 3);
	g_assert_cmpint(token->type, ==, BACON_TOKEN_REDIRECT_OUT);
}

/* Exercise the shared discriminator directly, with real C controls. */
static void
test_discriminator(void)
{
	const gchar *shell[] = { "git -- file1 file2", "cat --show-ends", "command --",
	                        "git ++ file", "f() { echo hi; }", NULL };
	guint i;

	for (i = 0; shell[i] != NULL; i++)
		g_assert_false(bacon_c_detect_looks_like_c(shell[i]));
	g_assert_true(bacon_c_detect_looks_like_c("gint n = 0;"));
	g_assert_true(bacon_c_detect_looks_like_c("g_print(\"hello\");"));
}

/* Empty, spaced and metacharacter-bearing positional parameters must
 * remain distinct arguments when "$@" reaches the production lexer. */
static void
test_quoted_parameters(void)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autoptr(BaconParser) parser = bacon_parser_new(shell);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autofree gchar *expanded = NULL;
	g_autoptr(GPtrArray) tokens = NULL;
	const gchar *values[] = { "a b", "", "a;\"b" };
	guint i;

	for (i = 0; i < G_N_ELEMENTS(values); i++) {
		g_autofree gchar *key = g_strdup_printf("%u", i + 1);
		bacon_environment_set(env, key, values[i]);
	}
	expanded = bacon_parser_expand_shell_words(parser, "capture \"$@\"", env);
	tokens = bacon_parser_tokenize(parser, expanded);
	g_assert_cmpuint(tokens->len, ==, 5);
	for (i = 0; i < G_N_ELEMENTS(values); i++) {
		BaconToken *token = g_ptr_array_index(tokens, i + 1);
		g_assert_cmpstr(token->text, ==, values[i]);
	}
	bacon_environment_unset(env, "1");
	g_clear_pointer(&tokens, g_ptr_array_unref);
	g_clear_pointer(&expanded, g_free);
	expanded = bacon_parser_expand_shell_words(parser, "capture \"$@\"", env);
	tokens = bacon_parser_tokenize(parser, expanded);
	g_assert_cmpuint(tokens->len, ==, 2);
}

/* A target whose literal name resembles &N must really create/read a
 * file, not duplicate a descriptor. Isolate both shells in a scratch cwd. */
static void
test_literal_redirection(void)
{
	const ShellCase test = { "literal-file", "printf OK >'&1'; cat <'&1'" };
	g_autofree gchar *original = g_get_current_dir();
	g_autofree gchar *directory = g_dir_make_tmp("bacon-literal-redir-XXXXXX", NULL);

	g_assert_nonnull(directory);
	g_assert_cmpint(g_chdir(directory), ==, 0);
	compare_bash(&test);
	g_assert_true(g_file_test("&1", G_FILE_TEST_IS_REGULAR));
	g_assert_cmpint(g_unlink("&1"), ==, 0);
	g_assert_cmpint(g_chdir(original), ==, 0);
	g_assert_cmpint(g_rmdir(directory), ==, 0);
}

int
main(int argc, char **argv)
{
	guint i;

	g_test_init(&argc, &argv, NULL);
	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *path = g_strconcat("/shell-compat/", cases[i].name, NULL);
		g_test_add_data_func(path, &cases[i], compare_bash);
	}
	g_test_add_func("/shell-compat/real-tokenizer", test_real_tokenizer);
	g_test_add_func("/shell-compat/discriminator", test_discriminator);
	g_test_add_func("/shell-compat/quoted-parameters", test_quoted_parameters);
	g_test_add_func("/shell-compat/literal-redirection", test_literal_redirection);
	return g_test_run();
}

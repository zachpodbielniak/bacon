/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-new-builtins.c - Tests for new builtin commands:
 *   echo, test/[, umask, unalias
 *
 * printf, read, eval, trap, and wait are harder to unit test
 * without interactive I/O, so we focus on the ones with clean
 * testable interfaces.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../src/bacon-types.h"
#include "../src/interfaces/bacon-executable.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-test-command.h"
#include "../src/commands/bacon-umask-command.h"
#include "../src/commands/bacon-unalias-command.h"
#include "../src/core/bacon-shell.h"

/* ---- Helpers ---- */

static gint
run_cmd(BaconCommand *cmd, gpointer shell, ...)
{
	gchar *argv[32];
	va_list ap;
	gint argc;
	GError *error = NULL;
	gint ret;

	va_start(ap, shell);
	argc = 0;
	while (argc < 31) {
		gchar *arg;

		arg = va_arg(ap, gchar *);
		argv[argc] = arg;
		if (arg == NULL)
			break;
		argc++;
	}
	va_end(ap);

	ret = bacon_command_run(cmd, argc, argv, shell, &error);
	g_clear_error(&error);
	return ret;
}

/* ==== Echo Tests ==== */

static void
test_echo_basic(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();
	g_assert_nonnull(echo);

	/* echo with args should return 0 */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", "hello", "world", NULL), ==, 0);

	g_object_unref(echo);
}

static void
test_echo_no_args(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	/* echo with no args should just print newline, return 0 */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", NULL), ==, 0);

	g_object_unref(echo);
}

static void
test_echo_dash_n(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	/* echo -n should return 0 (suppresses newline) */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", "-n", "test", NULL), ==, 0);

	g_object_unref(echo);
}

static void
test_echo_dash_e(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	/* echo -e should return 0 (enables escape interpretation) */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", "-e", "hello\\nworld", NULL), ==, 0);

	g_object_unref(echo);
}

static void
test_echo_combined_flags(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	/* echo -ne should return 0 */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", "-ne", "test\\n", NULL), ==, 0);

	g_object_unref(echo);
}

static void
test_echo_metadata(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(echo)),
	                ==, "echo");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(echo)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(echo)));
	g_assert_true(BACON_IS_EXECUTABLE(echo));

	g_object_unref(echo);
}

static void
test_echo_dash_not_flag(void)
{
	BaconEchoCommand *echo;

	echo = bacon_echo_command_new();

	/* A dash followed by invalid flag chars should not be treated as a flag */
	g_assert_cmpint(run_cmd(BACON_COMMAND(echo), NULL,
	                "echo", "-xyz", NULL), ==, 0);

	g_object_unref(echo);
}

/* ==== Test/[ Command ==== */

static void
test_test_true_string(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* test "nonempty" -> true (0) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "nonempty", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(test_cmd);
}

static void
test_test_empty_string(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* test -z "" -> true (0) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-z", "", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(test_cmd);
}

static void
test_test_nonempty_string(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* test -n "hello" -> true (0) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-n", "hello", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* test -z "hello" -> false (1) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-z", "hello", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_string_equal(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* "foo" = "foo" -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "foo", "=", "foo", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* "foo" = "bar" -> false */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "foo", "=", "bar", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_string_not_equal(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* "foo" != "bar" -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "foo", "!=", "bar", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* "foo" != "foo" -> false */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "foo", "!=", "foo", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_integer_eq(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* 42 -eq 42 -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "42", "-eq", "42", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 42 -eq 43 -> false */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "42", "-eq", "43", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_integer_ne(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "1", "-ne", "2", NULL);
	g_assert_cmpint(ret, ==, 0);

	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "1", "-ne", "1", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_integer_lt_gt(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* 1 -lt 2 -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "1", "-lt", "2", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 2 -gt 1 -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "2", "-gt", "1", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 3 -lt 2 -> false */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "3", "-lt", "2", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_integer_le_ge(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* 5 -le 5 -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "5", "-le", "5", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5 -ge 3 -> true */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "5", "-ge", "3", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5 -le 4 -> false */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "5", "-le", "4", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_file_exists(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* /tmp should exist */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-e", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* nonexistent file */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-e", "/nonexistent_xyz_12345", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_file_is_dir(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-d", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* /etc/passwd is not a directory */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-d", "/etc/passwd", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_file_is_regular(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-f", "/etc/passwd", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* /tmp is a directory, not a regular file */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-f", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_file_readable(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "-r", "/etc/passwd", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(test_cmd);
}

static void
test_test_negation(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* ! -d /tmp -> false (negation of true) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "!", "-d", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 1);

	/* ! -d /nonexistent -> true (negation of false) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", "!", "-d", "/nonexistent_xyz", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(test_cmd);
}

static void
test_test_no_args(void)
{
	BaconTestCommand *test_cmd;
	gint ret;

	test_cmd = bacon_test_command_new();

	/* test with no expression -> false (1) */
	ret = run_cmd(BACON_COMMAND(test_cmd), NULL,
	              "test", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(test_cmd);
}

static void
test_test_metadata(void)
{
	BaconTestCommand *test_cmd;

	test_cmd = bacon_test_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(test_cmd)),
	                ==, "test");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(test_cmd)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(test_cmd)));
	g_assert_true(BACON_IS_EXECUTABLE(test_cmd));

	g_object_unref(test_cmd);
}

/* ==== Unalias Tests ==== */

static void
test_unalias_basic(void)
{
	BaconUnaliasCommand *unalias;
	BaconShell *shell;
	GError *error = NULL;
	gchar *argv[3];
	gint ret;

	unalias = bacon_unalias_command_new();
	shell = bacon_shell_new(0);

	/* Set up an alias first */
	bacon_shell_set_alias(shell, "ll", "ls -la");
	g_assert_true(bacon_shell_has_alias(shell, "ll"));

	/* Remove it */
	argv[0] = (gchar *)"unalias";
	argv[1] = (gchar *)"ll";
	argv[2] = NULL;
	ret = bacon_command_run(BACON_COMMAND(unalias), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);
	g_assert_false(bacon_shell_has_alias(shell, "ll"));

	g_object_unref(unalias);
	g_object_unref(shell);
}

static void
test_unalias_nonexistent(void)
{
	BaconUnaliasCommand *unalias;
	BaconShell *shell;
	GError *error = NULL;
	gchar *argv[3];
	gint ret;

	unalias = bacon_unalias_command_new();
	shell = bacon_shell_new(0);

	argv[0] = (gchar *)"unalias";
	argv[1] = (gchar *)"nonexistent_alias";
	argv[2] = NULL;
	ret = bacon_command_run(BACON_COMMAND(unalias), 2, argv, shell, &error);
	/* Bash returns 1 for unalias of non-existent alias */
	g_assert_cmpint(ret, ==, 1);

	g_clear_error(&error);
	g_object_unref(unalias);
	g_object_unref(shell);
}

static void
test_unalias_metadata(void)
{
	BaconUnaliasCommand *unalias;

	unalias = bacon_unalias_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(unalias)),
	                ==, "unalias");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(unalias)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(unalias)));

	g_object_unref(unalias);
}

/* ==== Umask Tests ==== */

static void
test_umask_get(void)
{
	BaconUmaskCommand *um;
	gint ret;

	um = bacon_umask_command_new();

	/* umask with no args should display current mask and return 0 */
	ret = run_cmd(BACON_COMMAND(um), NULL, "umask", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(um);
}

static void
test_umask_set_and_restore(void)
{
	BaconUmaskCommand *um;
	mode_t old_mask;
	gint ret;

	um = bacon_umask_command_new();

	/* Save current mask */
	old_mask = umask(0);
	umask(old_mask);

	/* Set to 0077 */
	ret = run_cmd(BACON_COMMAND(um), NULL, "umask", "0077", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* Verify it was set */
	{
		mode_t current;

		current = umask(0);
		umask(current);
		g_assert_cmpuint(current, ==, 0077);
	}

	/* Restore original mask */
	umask(old_mask);

	g_object_unref(um);
}

static void
test_umask_metadata(void)
{
	BaconUmaskCommand *um;

	um = bacon_umask_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(um)),
	                ==, "umask");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(um)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(um)));

	g_object_unref(um);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* echo */
	g_test_add_func("/builtins/echo/basic",          test_echo_basic);
	g_test_add_func("/builtins/echo/no-args",        test_echo_no_args);
	g_test_add_func("/builtins/echo/dash-n",         test_echo_dash_n);
	g_test_add_func("/builtins/echo/dash-e",         test_echo_dash_e);
	g_test_add_func("/builtins/echo/combined-flags", test_echo_combined_flags);
	g_test_add_func("/builtins/echo/metadata",       test_echo_metadata);
	g_test_add_func("/builtins/echo/dash-not-flag",  test_echo_dash_not_flag);

	/* test/[ */
	g_test_add_func("/builtins/test/true-string",     test_test_true_string);
	g_test_add_func("/builtins/test/empty-string",    test_test_empty_string);
	g_test_add_func("/builtins/test/nonempty-string",  test_test_nonempty_string);
	g_test_add_func("/builtins/test/string-equal",     test_test_string_equal);
	g_test_add_func("/builtins/test/string-not-equal", test_test_string_not_equal);
	g_test_add_func("/builtins/test/integer-eq",       test_test_integer_eq);
	g_test_add_func("/builtins/test/integer-ne",       test_test_integer_ne);
	g_test_add_func("/builtins/test/integer-lt-gt",    test_test_integer_lt_gt);
	g_test_add_func("/builtins/test/integer-le-ge",    test_test_integer_le_ge);
	g_test_add_func("/builtins/test/file-exists",      test_test_file_exists);
	g_test_add_func("/builtins/test/file-is-dir",      test_test_file_is_dir);
	g_test_add_func("/builtins/test/file-is-regular",  test_test_file_is_regular);
	g_test_add_func("/builtins/test/file-readable",    test_test_file_readable);
	g_test_add_func("/builtins/test/negation",         test_test_negation);
	g_test_add_func("/builtins/test/no-args",          test_test_no_args);
	g_test_add_func("/builtins/test/metadata",         test_test_metadata);

	/* unalias */
	g_test_add_func("/builtins/unalias/basic",        test_unalias_basic);
	g_test_add_func("/builtins/unalias/nonexistent",  test_unalias_nonexistent);
	g_test_add_func("/builtins/unalias/metadata",     test_unalias_metadata);

	/* umask */
	g_test_add_func("/builtins/umask/get",            test_umask_get);
	g_test_add_func("/builtins/umask/set-and-restore", test_umask_set_and_restore);
	g_test_add_func("/builtins/umask/metadata",       test_umask_metadata);

	return g_test_run();
}

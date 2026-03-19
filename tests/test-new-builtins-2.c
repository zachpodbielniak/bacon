/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-new-builtins-2.c - Tests for second batch of builtins:
 *   pwd, pushd/popd/dirs, unset, command, true, false,
 *   shift, exec, hash, let, help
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
#include "../src/commands/bacon-pwd-command.h"
#include "../src/commands/bacon-pushd-command.h"
#include "../src/commands/bacon-unset-command.h"
#include "../src/commands/bacon-command-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/commands/bacon-shift-command.h"
#include "../src/commands/bacon-exec-command.h"
#include "../src/commands/bacon-hash-command.h"
#include "../src/commands/bacon-let-command.h"
#include "../src/commands/bacon-help-command.h"
#include "../src/commands/bacon-cd-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	return bacon_shell_new(0);
}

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

/* ==== pwd Tests ==== */

static void
test_pwd_basic(void)
{
	BaconPwdCommand *pwd;
	gint ret;

	pwd = bacon_pwd_command_new();
	g_assert_nonnull(pwd);

	ret = run_cmd(BACON_COMMAND(pwd), NULL, "pwd", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(pwd);
}

static void
test_pwd_dash_p(void)
{
	BaconPwdCommand *pwd;
	gint ret;

	pwd = bacon_pwd_command_new();

	ret = run_cmd(BACON_COMMAND(pwd), NULL, "pwd", "-P", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(pwd);
}

static void
test_pwd_dash_l(void)
{
	BaconPwdCommand *pwd;
	gint ret;

	pwd = bacon_pwd_command_new();

	ret = run_cmd(BACON_COMMAND(pwd), NULL, "pwd", "-L", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(pwd);
}

static void
test_pwd_null_shell(void)
{
	BaconPwdCommand *pwd;
	gint ret;

	pwd = bacon_pwd_command_new();

	/* Should gracefully fall back to getcwd */
	ret = run_cmd(BACON_COMMAND(pwd), NULL, "pwd", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(pwd);
}

static void
test_pwd_metadata(void)
{
	BaconPwdCommand *pwd;

	pwd = bacon_pwd_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(pwd)), ==, "pwd");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(pwd)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(pwd)));
	g_assert_true(BACON_IS_EXECUTABLE(pwd));

	g_object_unref(pwd);
}

/* ==== pushd/popd/dirs Tests ==== */

static void
test_pushd_basic(void)
{
	BaconPushdCommand *pushd;
	BaconShell *shell;
	gchar *original_dir;
	gint ret;

	shell = make_shell();
	pushd = bacon_pushd_command_new();
	original_dir = g_get_current_dir();

	ret = run_cmd(BACON_COMMAND(pushd), shell, "pushd", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 0);

	{
		gchar *cwd;

		cwd = g_get_current_dir();
		g_assert_cmpstr(cwd, ==, "/tmp");
		g_free(cwd);
	}

	/* Restore */
	chdir(original_dir);
	g_free(original_dir);
	g_object_unref(pushd);
	g_object_unref(shell);
}

static void
test_pushd_popd(void)
{
	BaconPushdCommand *pushd;
	BaconShell *shell;
	gchar *original_dir;
	gint ret;

	shell = make_shell();
	pushd = bacon_pushd_command_new();
	original_dir = g_get_current_dir();

	/* pushd /tmp */
	ret = run_cmd(BACON_COMMAND(pushd), shell, "pushd", "/tmp", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* pushd /var */
	ret = run_cmd(BACON_COMMAND(pushd), shell, "pushd", "/var", NULL);
	g_assert_cmpint(ret, ==, 0);

	{
		gchar *cwd;

		cwd = g_get_current_dir();
		g_assert_cmpstr(cwd, ==, "/var");
		g_free(cwd);
	}

	/* popd should go back to /tmp (same instance shares dir stack) */
	ret = run_cmd(BACON_COMMAND(pushd), shell, "popd", NULL);
	g_assert_cmpint(ret, ==, 0);

	{
		gchar *cwd;

		cwd = g_get_current_dir();
		g_assert_cmpstr(cwd, ==, "/tmp");
		g_free(cwd);
	}

	chdir(original_dir);
	g_free(original_dir);
	g_object_unref(pushd);
	g_object_unref(shell);
}

static void
test_popd_empty_stack(void)
{
	BaconPushdCommand *popd;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	popd = bacon_pushd_command_new();

	/* popd on empty stack should fail */
	ret = run_cmd(BACON_COMMAND(popd), shell, "popd", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(popd);
	g_object_unref(shell);
}

static void
test_dirs_basic(void)
{
	BaconPushdCommand *dirs;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	dirs = bacon_pushd_command_new();

	/* dirs should always succeed */
	ret = run_cmd(BACON_COMMAND(dirs), shell, "dirs", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(dirs);
	g_object_unref(shell);
}

static void
test_pushd_nonexistent(void)
{
	BaconPushdCommand *pushd;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	pushd = bacon_pushd_command_new();

	ret = run_cmd(BACON_COMMAND(pushd), shell,
	              "pushd", "/nonexistent_dir_xyz_bacon_test", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(pushd);
	g_object_unref(shell);
}

static void
test_pushd_metadata(void)
{
	BaconPushdCommand *pushd;

	pushd = bacon_pushd_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(pushd)),
	                ==, "pushd");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(pushd)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(pushd)));

	g_object_unref(pushd);
}

/* ==== unset Tests ==== */

static void
test_unset_variable(void)
{
	BaconUnsetCommand *unset;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	unset = bacon_unset_command_new();

	/* Set a variable first */
	bacon_environment_set(env, "BACON_TEST_UNSET", "hello");
	g_assert_nonnull(bacon_environment_get(env, "BACON_TEST_UNSET"));

	/* Unset it */
	ret = run_cmd(BACON_COMMAND(unset), shell,
	              "unset", "BACON_TEST_UNSET", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* Verify it's gone */
	g_assert_null(bacon_environment_get(env, "BACON_TEST_UNSET"));

	g_object_unref(unset);
	g_object_unref(shell);
}

static void
test_unset_nonexistent(void)
{
	BaconUnsetCommand *unset;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	unset = bacon_unset_command_new();

	/* Unset of non-existent variable should succeed */
	ret = run_cmd(BACON_COMMAND(unset), shell,
	              "unset", "BACON_NONEXISTENT_XYZ", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(unset);
	g_object_unref(shell);
}

static void
test_unset_no_args(void)
{
	BaconUnsetCommand *unset;
	gint ret;

	unset = bacon_unset_command_new();

	/* unset with no args should fail */
	ret = run_cmd(BACON_COMMAND(unset), NULL, "unset", NULL);
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(unset);
}

static void
test_unset_multiple(void)
{
	BaconUnsetCommand *unset;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	unset = bacon_unset_command_new();

	bacon_environment_set(env, "BACON_A", "1");
	bacon_environment_set(env, "BACON_B", "2");

	ret = run_cmd(BACON_COMMAND(unset), shell,
	              "unset", "BACON_A", "BACON_B", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_assert_null(bacon_environment_get(env, "BACON_A"));
	g_assert_null(bacon_environment_get(env, "BACON_B"));

	g_object_unref(unset);
	g_object_unref(shell);
}

static void
test_unset_dash_v(void)
{
	BaconUnsetCommand *unset;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	unset = bacon_unset_command_new();

	bacon_environment_set(env, "BACON_TEST_V", "value");

	ret = run_cmd(BACON_COMMAND(unset), shell,
	              "unset", "-v", "BACON_TEST_V", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_null(bacon_environment_get(env, "BACON_TEST_V"));

	g_object_unref(unset);
	g_object_unref(shell);
}

static void
test_unset_metadata(void)
{
	BaconUnsetCommand *unset;

	unset = bacon_unset_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(unset)),
	                ==, "unset");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(unset)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(unset)));

	g_object_unref(unset);
}

/* ==== command Tests ==== */

static void
test_command_dash_v_found(void)
{
	BaconCommandCommand *cmd;
	gint ret;

	cmd = bacon_command_command_new();

	/* 'ls' should be found */
	ret = run_cmd(BACON_COMMAND(cmd), NULL,
	              "command", "-v", "ls", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(cmd);
}

static void
test_command_dash_v_not_found(void)
{
	BaconCommandCommand *cmd;
	gint ret;

	cmd = bacon_command_command_new();

	ret = run_cmd(BACON_COMMAND(cmd), NULL,
	              "command", "-v", "nonexistent_cmd_xyz_bacon_12345", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(cmd);
}

static void
test_command_dash_V(void)
{
	BaconCommandCommand *cmd;
	gint ret;

	cmd = bacon_command_command_new();

	ret = run_cmd(BACON_COMMAND(cmd), NULL,
	              "command", "-V", "ls", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(cmd);
}

static void
test_command_no_args(void)
{
	BaconCommandCommand *cmd;
	gint ret;

	cmd = bacon_command_command_new();

	/* command with no args should return 0 */
	ret = run_cmd(BACON_COMMAND(cmd), NULL, "command", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(cmd);
}

static void
test_command_metadata(void)
{
	BaconCommandCommand *cmd;

	cmd = bacon_command_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(cmd)),
	                ==, "command");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(cmd)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(cmd)));
	g_assert_true(BACON_IS_EXECUTABLE(cmd));

	g_object_unref(cmd);
}

/* ==== true/false Tests ==== */

static void
test_true_always_zero(void)
{
	BaconTrueCommand *t;
	gint ret;

	t = bacon_true_command_new();

	ret = run_cmd(BACON_COMMAND(t), NULL, "true", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* true ignores all arguments */
	ret = run_cmd(BACON_COMMAND(t), NULL,
	              "true", "foo", "bar", "baz", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(t);
}

static void
test_true_as_colon(void)
{
	BaconTrueCommand *t;
	gint ret;

	t = bacon_true_command_new();

	/* : is an alias for true */
	ret = run_cmd(BACON_COMMAND(t), NULL, ":", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(t);
}

static void
test_true_metadata(void)
{
	BaconTrueCommand *t;

	t = bacon_true_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(t)), ==, "true");
	g_assert_true(BACON_IS_EXECUTABLE(t));

	g_object_unref(t);
}

static void
test_false_always_one(void)
{
	BaconFalseCommand *f;
	gint ret;

	f = bacon_false_command_new();

	ret = run_cmd(BACON_COMMAND(f), NULL, "false", NULL);
	g_assert_cmpint(ret, ==, 1);

	/* false ignores all arguments */
	ret = run_cmd(BACON_COMMAND(f), NULL,
	              "false", "any", "args", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(f);
}

static void
test_false_metadata(void)
{
	BaconFalseCommand *f;

	f = bacon_false_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(f)), ==, "false");
	g_assert_true(BACON_IS_EXECUTABLE(f));

	g_object_unref(f);
}

/* ==== shift Tests ==== */

static void
test_shift_basic(void)
{
	BaconShiftCommand *shift;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	shift = bacon_shift_command_new();

	/* Set up positional parameters */
	bacon_environment_set(env, "#", "3");
	bacon_environment_set(env, "1", "a");
	bacon_environment_set(env, "2", "b");
	bacon_environment_set(env, "3", "c");

	ret = run_cmd(BACON_COMMAND(shift), shell, "shift", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* $# should be 2, $1 should be "b", $2 should be "c" */
	g_assert_cmpstr(bacon_environment_get(env, "#"), ==, "2");
	g_assert_cmpstr(bacon_environment_get(env, "1"), ==, "b");
	g_assert_cmpstr(bacon_environment_get(env, "2"), ==, "c");

	g_object_unref(shift);
	g_object_unref(shell);
}

static void
test_shift_by_n(void)
{
	BaconShiftCommand *shift;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	shift = bacon_shift_command_new();

	bacon_environment_set(env, "#", "4");
	bacon_environment_set(env, "1", "a");
	bacon_environment_set(env, "2", "b");
	bacon_environment_set(env, "3", "c");
	bacon_environment_set(env, "4", "d");

	ret = run_cmd(BACON_COMMAND(shift), shell, "shift", "2", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_assert_cmpstr(bacon_environment_get(env, "#"), ==, "2");
	g_assert_cmpstr(bacon_environment_get(env, "1"), ==, "c");
	g_assert_cmpstr(bacon_environment_get(env, "2"), ==, "d");

	g_object_unref(shift);
	g_object_unref(shell);
}

static void
test_shift_zero(void)
{
	BaconShiftCommand *shift;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	shift = bacon_shift_command_new();

	bacon_environment_set(env, "#", "2");
	bacon_environment_set(env, "1", "a");
	bacon_environment_set(env, "2", "b");

	/* shift 0 should be a no-op */
	ret = run_cmd(BACON_COMMAND(shift), shell, "shift", "0", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_assert_cmpstr(bacon_environment_get(env, "#"), ==, "2");
	g_assert_cmpstr(bacon_environment_get(env, "1"), ==, "a");

	g_object_unref(shift);
	g_object_unref(shell);
}

static void
test_shift_too_many(void)
{
	BaconShiftCommand *shift;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	shift = bacon_shift_command_new();

	bacon_environment_set(env, "#", "2");
	bacon_environment_set(env, "1", "a");
	bacon_environment_set(env, "2", "b");

	/* shift 5 when only 2 params should fail */
	ret = run_cmd(BACON_COMMAND(shift), shell, "shift", "5", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shift);
	g_object_unref(shell);
}

static void
test_shift_null_shell(void)
{
	BaconShiftCommand *shift;
	gint ret;

	shift = bacon_shift_command_new();

	/* shift with no shell should fail gracefully */
	ret = run_cmd(BACON_COMMAND(shift), NULL, "shift", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(shift);
}

static void
test_shift_metadata(void)
{
	BaconShiftCommand *shift;

	shift = bacon_shift_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(shift)),
	                ==, "shift");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(shift)));

	g_object_unref(shift);
}

/* ==== exec Tests ==== */

static void
test_exec_no_args(void)
{
	BaconExecCommand *exec;
	gint ret;

	exec = bacon_exec_command_new();

	/* exec with no args should return 0 (redirect-only case) */
	ret = run_cmd(BACON_COMMAND(exec), NULL, "exec", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(exec);
}

static void
test_exec_metadata(void)
{
	BaconExecCommand *exec;

	exec = bacon_exec_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(exec)),
	                ==, "exec");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(exec)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(exec)));
	g_assert_true(BACON_IS_EXECUTABLE(exec));

	g_object_unref(exec);
}

/* Note: We can't test exec with a real command because it replaces
 * the current process (killing the test runner). We test the no-args
 * case which returns 0 for redirect-only usage. */

/* ==== hash Tests ==== */

static void
test_hash_empty(void)
{
	BaconHashCommand *hash;
	gint ret;

	hash = bacon_hash_command_new();

	/* hash with empty cache should succeed */
	ret = run_cmd(BACON_COMMAND(hash), NULL, "hash", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(hash);
}

static void
test_hash_add(void)
{
	BaconHashCommand *hash;
	gint ret;

	hash = bacon_hash_command_new();

	/* hash ls should find it and cache it */
	ret = run_cmd(BACON_COMMAND(hash), NULL, "hash", "ls", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* Now list should show it */
	ret = run_cmd(BACON_COMMAND(hash), NULL, "hash", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(hash);
}

static void
test_hash_not_found(void)
{
	BaconHashCommand *hash;
	gint ret;

	hash = bacon_hash_command_new();

	/* hash nonexistent command should fail */
	ret = run_cmd(BACON_COMMAND(hash), NULL,
	              "hash", "nonexistent_cmd_xyz_bacon_12345", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(hash);
}

static void
test_hash_reset(void)
{
	BaconHashCommand *hash;
	gint ret;

	hash = bacon_hash_command_new();

	/* Add something */
	ret = run_cmd(BACON_COMMAND(hash), NULL, "hash", "ls", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* Reset */
	ret = run_cmd(BACON_COMMAND(hash), NULL, "hash", "-r", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(hash);
}

static void
test_hash_multiple(void)
{
	BaconHashCommand *hash;
	gint ret;

	hash = bacon_hash_command_new();

	/* hash multiple existing commands */
	ret = run_cmd(BACON_COMMAND(hash), NULL,
	              "hash", "ls", "cat", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(hash);
}

static void
test_hash_metadata(void)
{
	BaconHashCommand *hash;

	hash = bacon_hash_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(hash)),
	                ==, "hash");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(hash)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(hash)));

	g_object_unref(hash);
}

/* ==== let Tests ==== */

static void
test_let_basic_addition(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 2+3 = 5 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "2+3", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_zero_result(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 0 evaluates to zero -> return 1 */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "0", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_multiplication(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "6*7", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_division(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 10/2 = 5 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "10/2", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_modulo(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 10%3 = 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "10%3", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 10%5 = 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "10%5", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_comparison(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 5==5 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5==5", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5!=5 -> 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5!=5", NULL);
	g_assert_cmpint(ret, ==, 1);

	/* 3<5 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "3<5", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5>3 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5>3", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5<=5 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5<=5", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 5>=6 -> 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5>=6", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_logical(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 1&&1 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "1&&1", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 1&&0 -> 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "1&&0", NULL);
	g_assert_cmpint(ret, ==, 1);

	/* 0||1 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "0||1", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 0||0 -> 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "0||0", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_parentheses(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* (2+3)*4 = 20 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "(2+3)*4", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_negation(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* !0 -> 1 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "!0", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* !1 -> 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "!1", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_unary_minus(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* -5+10 = 5 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "-5+10", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_exponentiation(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* 2**10 = 1024 (non-zero -> return 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "2**10", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* 0**5 = 0 (zero -> return 1) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "0**5", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_multiple_exprs(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* Multiple expressions: result is from last one */
	/* 5+3 = 8, 0 -> return 1 (last was 0) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "5+3", "0", NULL);
	g_assert_cmpint(ret, ==, 1);

	/* 0, 5+3 -> return 0 (last was 8, non-zero) */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", "0", "5+3", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(let);
}

static void
test_let_no_args(void)
{
	BaconLetCommand *let;
	gint ret;

	let = bacon_let_command_new();

	/* let with no expression should return 1 */
	ret = run_cmd(BACON_COMMAND(let), NULL, "let", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(let);
}

static void
test_let_metadata(void)
{
	BaconLetCommand *let;

	let = bacon_let_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(let)),
	                ==, "let");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(let)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(let)));

	g_object_unref(let);
}

/* ==== help Tests ==== */

static void
test_help_list_all(void)
{
	BaconHelpCommand *help;
	BaconShell *shell;
	BaconCdCommand *cd_cmd;
	BaconCommand *cmd;
	gint ret;

	shell = make_shell();
	help = bacon_help_command_new();

	/* Register at least one builtin so help has something to list */
	cd_cmd = bacon_cd_command_new();
	cmd = BACON_COMMAND(cd_cmd);
	bacon_shell_register_builtin(shell, "cd", cmd);
	g_object_unref(cmd);

	ret = run_cmd(BACON_COMMAND(help), shell, "help", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(help);
	g_object_unref(shell);
}

static void
test_help_specific_builtin(void)
{
	BaconHelpCommand *help;
	BaconShell *shell;
	BaconCdCommand *cd_cmd;
	BaconCommand *cmd;
	gint ret;

	shell = make_shell();
	help = bacon_help_command_new();

	cd_cmd = bacon_cd_command_new();
	cmd = BACON_COMMAND(cd_cmd);
	bacon_shell_register_builtin(shell, "cd", cmd);
	g_object_unref(cmd);

	ret = run_cmd(BACON_COMMAND(help), shell, "help", "cd", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(help);
	g_object_unref(shell);
}

static void
test_help_not_found(void)
{
	BaconHelpCommand *help;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	help = bacon_help_command_new();

	ret = run_cmd(BACON_COMMAND(help), shell,
	              "help", "nonexistent_builtin_xyz", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(help);
	g_object_unref(shell);
}

static void
test_help_null_shell(void)
{
	BaconHelpCommand *help;
	gint ret;

	help = bacon_help_command_new();

	/* help with no shell should fail */
	ret = run_cmd(BACON_COMMAND(help), NULL, "help", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(help);
}

static void
test_help_metadata(void)
{
	BaconHelpCommand *help;

	help = bacon_help_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(help)),
	                ==, "help");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(help)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(help)));

	g_object_unref(help);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* pwd */
	g_test_add_func("/builtins2/pwd/basic",      test_pwd_basic);
	g_test_add_func("/builtins2/pwd/dash-p",     test_pwd_dash_p);
	g_test_add_func("/builtins2/pwd/dash-l",     test_pwd_dash_l);
	g_test_add_func("/builtins2/pwd/null-shell",  test_pwd_null_shell);
	g_test_add_func("/builtins2/pwd/metadata",    test_pwd_metadata);

	/* pushd/popd/dirs */
	g_test_add_func("/builtins2/pushd/basic",        test_pushd_basic);
	g_test_add_func("/builtins2/pushd/popd",         test_pushd_popd);
	g_test_add_func("/builtins2/popd/empty-stack",   test_popd_empty_stack);
	g_test_add_func("/builtins2/dirs/basic",         test_dirs_basic);
	g_test_add_func("/builtins2/pushd/nonexistent",  test_pushd_nonexistent);
	g_test_add_func("/builtins2/pushd/metadata",     test_pushd_metadata);

	/* unset */
	g_test_add_func("/builtins2/unset/variable",    test_unset_variable);
	g_test_add_func("/builtins2/unset/nonexistent",  test_unset_nonexistent);
	g_test_add_func("/builtins2/unset/no-args",      test_unset_no_args);
	g_test_add_func("/builtins2/unset/multiple",     test_unset_multiple);
	g_test_add_func("/builtins2/unset/dash-v",       test_unset_dash_v);
	g_test_add_func("/builtins2/unset/metadata",     test_unset_metadata);

	/* command */
	g_test_add_func("/builtins2/command/dash-v-found",     test_command_dash_v_found);
	g_test_add_func("/builtins2/command/dash-v-not-found", test_command_dash_v_not_found);
	g_test_add_func("/builtins2/command/dash-V",           test_command_dash_V);
	g_test_add_func("/builtins2/command/no-args",          test_command_no_args);
	g_test_add_func("/builtins2/command/metadata",         test_command_metadata);

	/* true/false */
	g_test_add_func("/builtins2/true/always-zero",   test_true_always_zero);
	g_test_add_func("/builtins2/true/as-colon",      test_true_as_colon);
	g_test_add_func("/builtins2/true/metadata",      test_true_metadata);
	g_test_add_func("/builtins2/false/always-one",   test_false_always_one);
	g_test_add_func("/builtins2/false/metadata",     test_false_metadata);

	/* shift */
	g_test_add_func("/builtins2/shift/basic",       test_shift_basic);
	g_test_add_func("/builtins2/shift/by-n",        test_shift_by_n);
	g_test_add_func("/builtins2/shift/zero",        test_shift_zero);
	g_test_add_func("/builtins2/shift/too-many",    test_shift_too_many);
	g_test_add_func("/builtins2/shift/null-shell",   test_shift_null_shell);
	g_test_add_func("/builtins2/shift/metadata",     test_shift_metadata);

	/* exec */
	g_test_add_func("/builtins2/exec/no-args",   test_exec_no_args);
	g_test_add_func("/builtins2/exec/metadata",  test_exec_metadata);

	/* hash */
	g_test_add_func("/builtins2/hash/empty",     test_hash_empty);
	g_test_add_func("/builtins2/hash/add",       test_hash_add);
	g_test_add_func("/builtins2/hash/not-found",  test_hash_not_found);
	g_test_add_func("/builtins2/hash/reset",      test_hash_reset);
	g_test_add_func("/builtins2/hash/multiple",   test_hash_multiple);
	g_test_add_func("/builtins2/hash/metadata",   test_hash_metadata);

	/* let */
	g_test_add_func("/builtins2/let/basic-addition",   test_let_basic_addition);
	g_test_add_func("/builtins2/let/zero-result",      test_let_zero_result);
	g_test_add_func("/builtins2/let/multiplication",   test_let_multiplication);
	g_test_add_func("/builtins2/let/division",         test_let_division);
	g_test_add_func("/builtins2/let/modulo",           test_let_modulo);
	g_test_add_func("/builtins2/let/comparison",       test_let_comparison);
	g_test_add_func("/builtins2/let/logical",          test_let_logical);
	g_test_add_func("/builtins2/let/parentheses",      test_let_parentheses);
	g_test_add_func("/builtins2/let/negation",         test_let_negation);
	g_test_add_func("/builtins2/let/unary-minus",      test_let_unary_minus);
	g_test_add_func("/builtins2/let/exponentiation",   test_let_exponentiation);
	g_test_add_func("/builtins2/let/multiple-exprs",   test_let_multiple_exprs);
	g_test_add_func("/builtins2/let/no-args",          test_let_no_args);
	g_test_add_func("/builtins2/let/metadata",         test_let_metadata);

	/* help */
	g_test_add_func("/builtins2/help/list-all",       test_help_list_all);
	g_test_add_func("/builtins2/help/specific",       test_help_specific_builtin);
	g_test_add_func("/builtins2/help/not-found",      test_help_not_found);
	g_test_add_func("/builtins2/help/null-shell",     test_help_null_shell);
	g_test_add_func("/builtins2/help/metadata",       test_help_metadata);

	return g_test_run();
}

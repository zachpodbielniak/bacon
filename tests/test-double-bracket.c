/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-double-bracket.c - Tests for the [[ ]] extended test command.
 *
 * Focuses on file-test operator parity with the `test` builtin.  The
 * double-bracket evaluator historically handled only -e -f -d -r -w -x
 * -s; -L -h -p -S -b -c were missing, so `[[ -L symlink ]]` returned
 * false while `test -L symlink` returned true.  These cases pin every
 * file operator to bash semantics and assert [[ ]] and `test` agree.
 *
 * Each test runs in its own temp directory (chdir'd into) so relative
 * paths resolve against a known fixture, then restores cwd and removes
 * the tree.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-test-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"

/* ---- Shell fixture ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	bacon_shell_register_builtin(shell, "test",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "[",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));

	return shell;
}

/* ---- File helpers ---- */

static void
touch(const gchar *dir, const gchar *name)
{
	gchar *path;
	FILE *f;

	path = g_build_filename(dir, name, NULL);
	f = fopen(path, "w");
	g_assert_nonnull(f);
	fclose(f);
	g_free(path);
}

static void
write_file(const gchar *dir, const gchar *name, const gchar *contents)
{
	gchar *path;
	FILE *f;

	path = g_build_filename(dir, name, NULL);
	f = fopen(path, "w");
	g_assert_nonnull(f);
	fputs(contents, f);
	fclose(f);
	g_free(path);
}

static void
rm_rf(const gchar *dir)
{
	gchar *cmd;

	cmd = g_strdup_printf("rm -rf '%s'", dir);
	system(cmd);
	g_free(cmd);
}

/*
 * Fixture wrapper: create a fresh temp dir, chdir into it, run the test
 * body (which receives the dir path), then restore cwd and clean up.
 */
static void
with_tmp_dir(void (*body)(BaconShell *shell, const gchar *dir))
{
	g_autoptr(BaconShell) shell = NULL;
	g_autofree gchar *dir = NULL;
	g_autofree gchar *cwd = NULL;

	shell = make_shell();
	dir = g_dir_make_tmp("bacon-dblbracket-XXXXXX", NULL);
	g_assert_nonnull(dir);
	cwd = g_get_current_dir();
	g_assert_cmpint(chdir(dir), ==, 0);

	body(shell, dir);

	g_assert_cmpint(chdir(cwd), ==, 0);
	rm_rf(dir);
}

/* [[ ]] returns 0 for true, 1 for false. */
#define ASSERT_DBL_TRUE(shell, expr) \
	G_STMT_START { \
		gint _r = bacon_shell_execute_line((shell), (expr)); \
		g_assert_cmpint(_r, ==, 0); \
	} G_STMT_END

#define ASSERT_DBL_FALSE(shell, expr) \
	G_STMT_START { \
		gint _r = bacon_shell_execute_line((shell), (expr)); \
		g_assert_cmpint(_r, ==, 1); \
	} G_STMT_END

/* ================================================================
 *                    FILE-TEST OPERATORS
 * ================================================================ */

static void
dbl_file_L_symlink(BaconShell *shell, const gchar *dir)
{
	gchar *target;
	gchar *link;

	(void)dir;
	touch(dir, "real");
	target = g_build_filename(dir, "real", NULL);
	link = g_build_filename(dir, "link", NULL);
	g_assert_cmpint(symlink(target, link), ==, 0);

	ASSERT_DBL_TRUE(shell, "[[ -L link ]]");
	ASSERT_DBL_TRUE(shell, "[[ -h link ]]");
	ASSERT_DBL_FALSE(shell, "[[ -L real ]]");
	ASSERT_DBL_FALSE(shell, "[[ -h real ]]");
	ASSERT_DBL_FALSE(shell, "[[ -L nope ]]");

	g_free(target);
	g_free(link);
}

static void
test_dbl_file_L_symlink(void)
{
	with_tmp_dir(dbl_file_L_symlink);
}

static void
dbl_file_f_regular(BaconShell *shell, const gchar *dir)
{
	(void)dir;
	touch(dir, "reg");

	ASSERT_DBL_TRUE(shell, "[[ -f reg ]]");
	ASSERT_DBL_FALSE(shell, "[[ -f . ]]");
	ASSERT_DBL_FALSE(shell, "[[ -f nofile ]]");
}

static void
test_dbl_file_f_regular(void)
{
	with_tmp_dir(dbl_file_f_regular);
}

static void
dbl_file_d(BaconShell *shell, const gchar *dir)
{
	(void)dir;
	touch(dir, "reg");

	ASSERT_DBL_TRUE(shell, "[[ -d . ]]");
	ASSERT_DBL_FALSE(shell, "[[ -d reg ]]");
	ASSERT_DBL_FALSE(shell, "[[ -d nofile ]]");
}

static void
test_dbl_file_d(void)
{
	with_tmp_dir(dbl_file_d);
}

static void
dbl_file_e(BaconShell *shell, const gchar *dir)
{
	(void)dir;
	touch(dir, "reg");

	ASSERT_DBL_TRUE(shell, "[[ -e reg ]]");
	ASSERT_DBL_TRUE(shell, "[[ -e . ]]");
	ASSERT_DBL_FALSE(shell, "[[ -e nofile ]]");
}

static void
test_dbl_file_e(void)
{
	with_tmp_dir(dbl_file_e);
}

static void
dbl_file_S_socket(BaconShell *shell, const gchar *dir)
{
	gchar *sockpath;
	int fd;
	struct sockaddr_un addr;

	sockpath = g_build_filename(dir, "sock", NULL);
	g_assert_cmpint((gint)strlen(sockpath), <, (gint)sizeof(addr.sun_path));
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	g_assert_cmpint(fd, >=, 0);
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strcpy(addr.sun_path, sockpath);
	g_assert_cmpint(bind(fd, (struct sockaddr *)&addr, sizeof(addr)), ==, 0);
	close(fd);

	ASSERT_DBL_TRUE(shell, "[[ -S sock ]]");
	ASSERT_DBL_FALSE(shell, "[[ -S reg ]]");
	touch(dir, "reg");
	ASSERT_DBL_FALSE(shell, "[[ -S reg ]]");

	g_free(sockpath);
}

static void
test_dbl_file_S_socket(void)
{
	with_tmp_dir(dbl_file_S_socket);
}

static void
dbl_file_p_pipe(BaconShell *shell, const gchar *dir)
{
	(void)shell;
	touch(dir, "reg");

	g_assert_cmpint(mkfifo("fifo", 0644), ==, 0);

	ASSERT_DBL_TRUE(shell, "[[ -p fifo ]]");
	ASSERT_DBL_FALSE(shell, "[[ -p reg ]]");
	ASSERT_DBL_FALSE(shell, "[[ -p nofile ]]");
}

static void
test_dbl_file_p_pipe(void)
{
	with_tmp_dir(dbl_file_p_pipe);
}

/* -c / -b on a real device: /dev/null is a char device, not a block
 * device, so it discriminates the two without needing a fixture. */
static void
dbl_file_c_and_b(BaconShell *shell, const gchar *dir)
{
	(void)dir;

	if (g_file_test("/dev/null", G_FILE_TEST_EXISTS)) {
		ASSERT_DBL_TRUE(shell, "[[ -c /dev/null ]]");
		ASSERT_DBL_FALSE(shell, "[[ -b /dev/null ]]");
	} else {
		g_test_skip("no /dev/null in this environment");
	}
}

static void
test_dbl_file_c_and_b(void)
{
	with_tmp_dir(dbl_file_c_and_b);
}

static void
dbl_file_rwx(BaconShell *shell, const gchar *dir)
{
	gchar *path;
	(void)dir;

	touch(dir, "f");
	path = g_build_filename(dir, "f", NULL);

	g_assert_cmpint(chmod(path, 0600), ==, 0);
	ASSERT_DBL_TRUE(shell, "[[ -r f ]]");
	ASSERT_DBL_TRUE(shell, "[[ -w f ]]");
	ASSERT_DBL_FALSE(shell, "[[ -x f ]]");

	g_assert_cmpint(chmod(path, 0700), ==, 0);
	ASSERT_DBL_TRUE(shell, "[[ -x f ]]");

	g_assert_cmpint(chmod(path, 0000), ==, 0);
	/* When run as root, access() is permissive; skip the negative
	 * checks in that case so the suite is portable. */
	if (geteuid() != 0) {
		ASSERT_DBL_FALSE(shell, "[[ -r f ]]");
		ASSERT_DBL_FALSE(shell, "[[ -w f ]]");
		ASSERT_DBL_FALSE(shell, "[[ -x f ]]");
	}

	g_assert_cmpint(chmod(path, 0600), ==, 0);
	g_free(path);
}

static void
test_dbl_file_rwx(void)
{
	with_tmp_dir(dbl_file_rwx);
}

static void
dbl_file_s_nonempty(BaconShell *shell, const gchar *dir)
{
	(void)dir;
	touch(dir, "empty");
	write_file(dir, "nonempty", "x");

	ASSERT_DBL_FALSE(shell, "[[ -s empty ]]");
	ASSERT_DBL_TRUE(shell, "[[ -s nonempty ]]");
	ASSERT_DBL_FALSE(shell, "[[ -s nofile ]]");
}

static void
test_dbl_file_s_nonempty(void)
{
	with_tmp_dir(dbl_file_s_nonempty);
}

/* ================================================================
 *                    STRING / LOGIC TESTS
 * ================================================================ */

static void
test_dbl_string_eq_ne(void)
{
	g_autoptr(BaconShell) shell = make_shell();

	ASSERT_DBL_TRUE(shell, "[[ a == a ]]");
	ASSERT_DBL_FALSE(shell, "[[ a == b ]]");
	ASSERT_DBL_TRUE(shell, "[[ a != b ]]");
	ASSERT_DBL_FALSE(shell, "[[ a != a ]]");
	ASSERT_DBL_TRUE(shell, "[[ a = a ]]");
}

static void
test_dbl_regex(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env;
	const gchar *g1;

	env = bacon_shell_get_environment(shell);

	ASSERT_DBL_TRUE(shell, "[[ foo123 =~ ^foo[0-9]+$ ]]");
	ASSERT_DBL_FALSE(shell, "[[ foo123 =~ ^bar ]]");

	ASSERT_DBL_TRUE(shell, "[[ hello42 =~ ([a-z]+)([0-9]+) ]]");
	g1 = bacon_environment_get(env, "BASH_REMATCH_1");
	g_assert_cmpstr(g1, ==, "hello");
}

static void
test_dbl_and_or_not(void)
{
	g_autoptr(BaconShell) shell = make_shell();

	ASSERT_DBL_TRUE(shell, "[[ -d . && -r . ]]");
	ASSERT_DBL_FALSE(shell, "[[ -d . && -r nofile ]]");
	ASSERT_DBL_TRUE(shell, "[[ -d nofile || -d . ]]");
	ASSERT_DBL_TRUE(shell, "[[ ! -e nofile ]]");
	ASSERT_DBL_FALSE(shell, "[[ ! -d . ]]");
}

static void
test_dbl_compare_lt_gt(void)
{
	g_autoptr(BaconShell) shell = make_shell();

	ASSERT_DBL_TRUE(shell, "[[ abc < def ]]");
	ASSERT_DBL_FALSE(shell, "[[ def < abc ]]");
	ASSERT_DBL_TRUE(shell, "[[ def > abc ]]");
	ASSERT_DBL_FALSE(shell, "[[ abc > def ]]");
}

/* ================================================================
 *                    PARITY WITH `test`
 * ================================================================ */

/* For every file-test operator, assert [[ ]] and `test` agree on a
 * matrix of fixtures (regular file, directory, missing).  This is the
 * regression guard that the two evaluators never drift again. */
static void
dbl_parity_with_test(BaconShell *shell, const gchar *dir)
{
	const gchar *ops[] = { "-e", "-f", "-d", "-r", "-w", "-x",
			       "-s", "-L", "-h", "-p", "-S", "-b", "-c" };
	const gchar *targets[] = { "reg", "." };
	gsize i;
	gsize j;

	touch(dir, "reg");

	for (i = 0; i < G_N_ELEMENTS(ops); i++) {
		gchar *bracket;
		gchar *testcmd;
		gint rb;
		gint rt;

		for (j = 0; j < G_N_ELEMENTS(targets); j++) {
			bracket = g_strdup_printf("[[ %s %s ]]",
						  ops[i], targets[j]);
			testcmd = g_strdup_printf("test %s %s",
						  ops[i], targets[j]);
			rb = bacon_shell_execute_line(shell, bracket);
			rt = bacon_shell_execute_line(shell, testcmd);
			/* Both should agree (both 0 or both nonzero). */
			g_assert_cmpint((rb == 0), ==, (rt == 0));
			g_free(bracket);
			g_free(testcmd);
		}

		/* Missing path: both false. */
		bracket = g_strdup_printf("[[ %s nofile ]]", ops[i]);
		testcmd = g_strdup_printf("test %s nofile", ops[i]);
		rb = bacon_shell_execute_line(shell, bracket);
		rt = bacon_shell_execute_line(shell, testcmd);
		g_assert_cmpint((rb == 0), ==, (rt == 0));
		g_free(bracket);
		g_free(testcmd);
	}
}

static void
test_dbl_parity_with_test(void)
{
	with_tmp_dir(dbl_parity_with_test);
}

/* ================================================================
 *                         MAIN
 * ================================================================ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	g_test_add_func("/dblbracket/file-L-symlink", test_dbl_file_L_symlink);
	g_test_add_func("/dblbracket/file-f-regular", test_dbl_file_f_regular);
	g_test_add_func("/dblbracket/file-d", test_dbl_file_d);
	g_test_add_func("/dblbracket/file-e", test_dbl_file_e);
	g_test_add_func("/dblbracket/file-S-socket", test_dbl_file_S_socket);
	g_test_add_func("/dblbracket/file-p-pipe", test_dbl_file_p_pipe);
	g_test_add_func("/dblbracket/file-c-and-b", test_dbl_file_c_and_b);
	g_test_add_func("/dblbracket/file-rwx", test_dbl_file_rwx);
	g_test_add_func("/dblbracket/file-s-nonempty", test_dbl_file_s_nonempty);

	g_test_add_func("/dblbracket/string-eq-ne", test_dbl_string_eq_ne);
	g_test_add_func("/dblbracket/regex", test_dbl_regex);
	g_test_add_func("/dblbracket/and-or-not", test_dbl_and_or_not);
	g_test_add_func("/dblbracket/compare-lt-gt", test_dbl_compare_lt_gt);

	g_test_add_func("/dblbracket/parity-with-test", test_dbl_parity_with_test);

	return g_test_run();
}
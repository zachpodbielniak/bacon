/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-pipeline-exec.c - End-to-end pipeline execution tests.
 *
 * These exercise the real pipeline path (forked stages + pipes), which
 * prior to this suite had no runtime coverage.  Output is captured by
 * redirecting the last stage to a temp file (`cmd | cmd > tmpfile`),
 * and exit status is read from bacon_shell_execute_line()'s return value
 * / bacon_shell_get_last_exit_code().
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <glib/gstdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-printf-command.h"
#include "../src/commands/bacon-read-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/commands/bacon-set-command.h"
#include "../src/commands/bacon-test-command.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	bacon_shell_register_builtin(shell, "echo",
		BACON_COMMAND(bacon_echo_command_new()));
	bacon_shell_register_builtin(shell, "printf",
		BACON_COMMAND(bacon_printf_command_new()));
	bacon_shell_register_builtin(shell, "read",
		BACON_COMMAND(bacon_read_command_new()));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));
	bacon_shell_register_builtin(shell, "set",
		BACON_COMMAND(g_object_new(BACON_TYPE_SET_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "test",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "[",
		BACON_COMMAND(bacon_test_command_new()));

	return shell;
}

static gchar *
make_tmpfile(void)
{
	gchar *path = NULL;
	gint fd;

	fd = g_file_open_tmp("bacon-pipe-XXXXXX", &path, NULL);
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

/* Run @cmd (which must write its final stdout to @tmpfile via `> tmpfile`)
 * and return the stripped file contents. */
static gchar *
run_and_read(BaconShell *shell, const gchar *cmd, const gchar *tmpfile)
{
	gchar *contents;

	(void)bacon_shell_execute_line(shell, cmd);
	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	/* g_strstrip modifies in place and returns the same pointer; the
	 * caller owns and frees it. */
	return g_strstrip(contents);
}

/* ---- Tests ---- */

static void
test_pipeline_single_stage(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd = g_strdup_printf("echo foo > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "foo");
}

static void
test_pipeline_two_stage(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd = g_strdup_printf("echo foo | cat > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "foo");
}

static void
test_pipeline_wc_count(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("printf 'a\\nb\\nc\\n' | wc -l > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	/* wc -l of a pipe prints just the count (no filename). */
	g_assert_cmpstr(out, ==, "3");
}

static void
test_pipeline_three_stage(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("echo foo | cat | cat > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "foo");
}

static void
test_pipeline_exit_last(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* Last stage determines the pipeline's exit code (no pipefail). */
	rc = bacon_shell_execute_line(shell, "true | false");
	g_assert_cmpint(rc, ==, 1);

	rc = bacon_shell_execute_line(shell, "false | true");
	g_assert_cmpint(rc, ==, 0);
}

static void
test_pipeline_pipefail(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	gint rc;

	/* Without pipefail: last stage wins -> 0. */
	rc = bacon_shell_execute_line(shell, "false | true");
	g_assert_cmpint(rc, ==, 0);

	/* With pipefail: any non-zero stage surfaces -> 1. */
	bacon_shell_execute_line(shell, "set -o pipefail");
	rc = bacon_shell_execute_line(shell, "false | true");
	g_assert_cmpint(rc, !=, 0);

	/* pipefail off again restores last-stage-wins. */
	bacon_shell_execute_line(shell, "set +o pipefail");
	rc = bacon_shell_execute_line(shell, "false | true");
	g_assert_cmpint(rc, ==, 0);
}

static void
test_pipeline_builtin_to_external(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd = g_strdup_printf("echo hi | cat > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "hi");
}

static void
test_pipeline_many_stages(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("echo data | cat | cat | cat | cat | cat | cat "
	                     "| cat | cat | cat | cat > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "data");
}

static void
test_pipeline_stdin_redir_and_pipe(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *src = make_tmpfile();
	g_autofree gchar *out = make_tmpfile();
	g_autofree gchar *cmd;
	g_autofree gchar *contents = NULL;

	/* Seed the source file. */
	{
		gint fd = open(src, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		g_assert_cmpint(fd, >=, 0);
		write(fd, "seeded\n", 7);
		close(fd);
	}

	cmd = g_strdup_printf("cat < %s | cat > %s", src, out);
	contents = run_and_read(shell, cmd, out);
	g_assert_cmpstr(contents, ==, "seeded");
}

static void
test_pipeline_head_limits(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("seq 5 | head -1 > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	g_assert_cmpstr(out, ==, "1");
}

static void
test_pipeline_sigpipe(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd;
	g_autofree gchar *out;
	gint rc;

	/* yes produces unbounded output; head -1 reads one line and exits,
	 * causing yes to receive SIGPIPE and terminate.  The pipeline must
	 * complete promptly and report a sane (zero, from head) exit code. */
	cmd = g_strdup_printf("yes | head -1 > %s", tmp);
	rc = bacon_shell_execute_line(shell, cmd);
	g_assert_cmpint(rc, ==, 0);

	/* head -1 of `yes` yields a single "y" line. */
	out = read_file(tmp);
	g_assert_nonnull(out);
	g_assert_cmpstr(out, ==, "y\n");
}

static void
test_pipeline_empty_producer(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("true | cat > %s", tmp);
	g_autofree gchar *out = run_and_read(shell, cmd, tmp);

	/* true produces no output; cat passes through empty. */
	g_assert_cmpstr(out, ==, "");
}

static void
test_pipeline_preserves_order(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *tmp = make_tmpfile();
	g_autofree gchar *cmd =
	    g_strdup_printf("printf '1\\n2\\n3\\n' | cat > %s", tmp);
	gchar *raw;
	gsize len = 0;

	(void)bacon_shell_execute_line(shell, cmd);
	g_assert_true(g_file_get_contents(tmp, &raw, &len, NULL));
	g_assert_cmpstr(raw, ==, "1\n2\n3\n");
	g_free(raw);
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	g_test_add_func("/pipeline/single-stage",       test_pipeline_single_stage);
	g_test_add_func("/pipeline/two-stage",          test_pipeline_two_stage);
	g_test_add_func("/pipeline/wc-count",           test_pipeline_wc_count);
	g_test_add_func("/pipeline/three-stage",        test_pipeline_three_stage);
	g_test_add_func("/pipeline/exit-last",          test_pipeline_exit_last);
	g_test_add_func("/pipeline/pipefail",           test_pipeline_pipefail);
	g_test_add_func("/pipeline/builtin-to-external", test_pipeline_builtin_to_external);
	g_test_add_func("/pipeline/many-stages",        test_pipeline_many_stages);
	g_test_add_func("/pipeline/stdin-redir-and-pipe", test_pipeline_stdin_redir_and_pipe);
	g_test_add_func("/pipeline/head-limits",        test_pipeline_head_limits);
	g_test_add_func("/pipeline/sigpipe",             test_pipeline_sigpipe);
	g_test_add_func("/pipeline/empty-producer",     test_pipeline_empty_producer);
	g_test_add_func("/pipeline/preserves-order",    test_pipeline_preserves_order);

	return g_test_run();
}
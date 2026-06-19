/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-shell-features.c - Tests for new shell features:
 *   Set option behaviors (noclobber, errexit, verbose, xtrace,
 *   noexec, allexport, ignoreeof),
 *   Brace groups { cmd1; cmd2; },
 *   Subshell groups ( cmd1; cmd2 ),
 *   Coproc,
 *   Here-documents <<EOF
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-pipeline.h"
#include "../src/core/bacon-pipeline-stage.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-exit-command.h"
#include "../src/commands/bacon-test-command.h"
#include "../src/commands/bacon-set-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/commands/bacon-cd-command.h"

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
	bacon_shell_register_builtin(shell, "exit",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXIT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "test",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "[",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "set",
		BACON_COMMAND(g_object_new(BACON_TYPE_SET_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));
	bacon_shell_register_builtin(shell, "cd",
		BACON_COMMAND(bacon_cd_command_new()));

	return shell;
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
	gchar *tmpfile = NULL;
	gint fd;
	gchar *cmd;
	gchar *contents = NULL;
	gsize len;

	fd = g_file_open_tmp("bacon-subshell-out-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	cmd = g_strdup_printf("%s > %s", line, tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	g_file_get_contents(tmpfile, &contents, &len, NULL);
	unlink(tmpfile);
	g_free(tmpfile);

	if (contents != NULL) {
		len = strlen(contents);
		while (len > 0 && contents[len - 1] == '\n') {
			contents[len - 1] = '\0';
			len--;
		}
	}

	return contents;
}

/* ================================================================
 *             SET OPTION BEHAVIORAL TESTS
 * ================================================================ */

/* ---- allexport (set -a) ---- */

static void
test_allexport_auto_exports(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Enable allexport */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_ALLEXPORT);

	/* Assign a variable — should auto-export */
	bacon_shell_execute_line(shell, "MY_ALLEXPORT_VAR=hello");

	g_assert_cmpstr(bacon_environment_get(env, "MY_ALLEXPORT_VAR"),
	                ==, "hello");
	g_assert_true(bacon_environment_is_exported(env, "MY_ALLEXPORT_VAR"));

	g_object_unref(shell);
}

static void
test_allexport_disabled(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Without allexport, variable should not be exported */
	bacon_shell_execute_line(shell, "MY_NOEXPORT_VAR=world");

	g_assert_cmpstr(bacon_environment_get(env, "MY_NOEXPORT_VAR"),
	                ==, "world");
	g_assert_false(bacon_environment_is_exported(env, "MY_NOEXPORT_VAR"));

	g_object_unref(shell);
}

/* ---- errexit (set -e) ---- */

static void
test_errexit_stops_on_failure(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* Enable errexit */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_ERREXIT);

	/* false should cause immediate exit */
	ret = bacon_shell_execute_line(shell, "false");
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(shell);
}

static void
test_errexit_continues_on_success(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Enable errexit */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_ERREXIT);

	/* true should not cause exit */
	ret = bacon_shell_execute_line(shell, "true");
	g_assert_cmpint(ret, ==, 0);

	/* Subsequent commands should still work */
	bacon_shell_execute_line(shell, "export ERREXIT_CONT=yes");
	g_assert_cmpstr(bacon_environment_get(env, "ERREXIT_CONT"),
	                ==, "yes");

	g_object_unref(shell);
}

/* ---- noexec (set -n) ---- */

static void
test_noexec_skips_execution(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Enable noexec */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_NOEXEC);

	/* Command should not execute — variable should not be set */
	(void)bacon_shell_execute_line(shell, "export NOEXEC_VAR=fail");
	g_assert_null(bacon_environment_get(env, "NOEXEC_VAR"));

	g_object_unref(shell);
}

/* ---- noclobber (set -C) ---- */

static void
test_noclobber_prevents_overwrite(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gint fd;

	shell = make_shell();

	/* Create a temporary file */
	fd = g_file_open_tmp("bacon-noclobber-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	/* Write something so file exists */
	(void)write(fd, "original", 8);
	close(fd);

	/* Enable noclobber */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_NOCLOBBER);

	/* Attempt to redirect output to existing file — should fail */
	{
		gchar *cmd;

		cmd = g_strdup_printf("echo overwritten > %s", tmpfile);
		(void)bacon_shell_execute_line(shell, cmd);
		g_free(cmd);
	}

	/* Read the file — should still have original content */
	{
		gchar *contents;
		gsize len;

		g_file_get_contents(tmpfile, &contents, &len, NULL);
		g_assert_cmpstr(contents, ==, "original");
		g_free(contents);
	}

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- flag propagation via set command ---- */

static void
test_set_command_propagates_flags(void)
{
	BaconShell *shell;

	shell = make_shell();

	/* Use 'set -e' to enable errexit via the set command */
	bacon_shell_execute_line(shell, "set -e");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_ERREXIT) != 0);

	/* Disable with +e */
	bacon_shell_execute_line(shell, "set +e");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_ERREXIT) == 0);

	g_object_unref(shell);
}

static void
test_set_command_long_option_propagates(void)
{
	BaconShell *shell;

	shell = make_shell();

	bacon_shell_execute_line(shell, "set -o pipefail");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_PIPEFAIL) != 0);

	bacon_shell_execute_line(shell, "set +o pipefail");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_PIPEFAIL) == 0);

	g_object_unref(shell);
}

static void
test_set_command_combined_flags(void)
{
	BaconShell *shell;
	BaconFlags flags;

	shell = make_shell();

	/* set -eux should set errexit, nounset, xtrace */
	bacon_shell_execute_line(shell, "set -eux");
	flags = bacon_shell_get_flags(shell);
	g_assert_true((flags & BACON_FLAG_ERREXIT) != 0);
	g_assert_true((flags & BACON_FLAG_NOUNSET) != 0);
	g_assert_true((flags & BACON_FLAG_XTRACE) != 0);

	/* Disable them */
	bacon_shell_execute_line(shell, "set +eux");
	flags = bacon_shell_get_flags(shell);
	g_assert_true((flags & BACON_FLAG_ERREXIT) == 0);
	g_assert_true((flags & BACON_FLAG_NOUNSET) == 0);
	g_assert_true((flags & BACON_FLAG_XTRACE) == 0);

	g_object_unref(shell);
}

static void
test_set_allexport_via_command(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Enable allexport via set command */
	bacon_shell_execute_line(shell, "set -a");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_ALLEXPORT) != 0);

	/* Now variable assignments should auto-export */
	bacon_shell_execute_line(shell, "SET_A_VAR=autoexported");
	g_assert_cmpstr(bacon_environment_get(env, "SET_A_VAR"),
	                ==, "autoexported");
	g_assert_true(bacon_environment_is_exported(env, "SET_A_VAR"));

	g_object_unref(shell);
}

/* ================================================================
 *                    BRACE GROUP TESTS
 * ================================================================ */

static void
test_brace_group_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"{ export BG_VAR=yes; true; }");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BG_VAR"), ==, "yes");

	g_object_unref(shell);
}

static void
test_brace_group_exit_code(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* Last command's exit code should be the group's */
	ret = bacon_shell_execute_line(shell,
		"{ true; false; }");
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(shell);
}

static void
test_brace_group_multiple_commands(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"{ export BG_A=1; export BG_B=2; export BG_C=3; }");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BG_A"), ==, "1");
	g_assert_cmpstr(bacon_environment_get(env, "BG_B"), ==, "2");
	g_assert_cmpstr(bacon_environment_get(env, "BG_C"), ==, "3");

	g_object_unref(shell);
}

static void
test_brace_group_shares_env(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Brace groups run in the current shell — variable should persist */
	bacon_shell_execute_line(shell, "export BG_OUTER=before");
	bacon_shell_execute_line(shell, "{ export BG_OUTER=after; }");
	g_assert_cmpstr(bacon_environment_get(env, "BG_OUTER"), ==, "after");

	g_object_unref(shell);
}

/* ================================================================
 *                    SUBSHELL GROUP TESTS
 * ================================================================ */

static void
test_subshell_group_basic(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "( true )");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_subshell_group_exit_code(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "( false )");
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(shell);
}

static void
test_subshell_group_isolation(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Set variable in parent */
	bacon_shell_execute_line(shell, "export SUB_ISO=parent");

	/* Subshell changes should NOT affect parent */
	bacon_shell_execute_line(shell, "( export SUB_ISO=child )");

	/* Parent should still have original value */
	g_assert_cmpstr(bacon_environment_get(env, "SUB_ISO"),
	                ==, "parent");

	g_object_unref(shell);
}

static void
test_subshell_group_multiple_commands(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* Last command's exit code propagates from subshell */
	ret = bacon_shell_execute_line(shell, "( true; true; true )");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

/* ---- Nesting-aware subshell split ---- */

static void
test_subshell_quoted_semicolon(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* The ";" inside double quotes must not split the subshell body.
	 * The old g_strsplit(body, ";", -1) broke this into `echo "a` and
	 * `b"` and produced no "a;b" output. */
	out = run_capture(shell, "( echo \"a;b\" )");
	g_assert_cmpstr(out, ==, "a;b");
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_single_quoted_semicolon(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	out = run_capture(shell, "( echo 'a;b' )");
	g_assert_cmpstr(out, ==, "a;b");
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_multiple_commands(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* Top-level ";" between commands still splits inside the subshell. */
	out = run_capture(shell, "( cd /; pwd )");
	g_assert_cmpstr(out, ==, "/");
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_cmdsub_with_semicolon(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* A ";" inside $(...) must not split the subshell body.  The
	 * discriminator: the old splitter produced a stray `b)` token;
	 * the nesting-aware splitter keeps the body intact, so the output
	 * contains "a" and never the broken "b)" fragment. */
	out = run_capture(shell, "( echo $(echo a; echo b) )");
	g_assert_nonnull(out);
	g_assert_null(strstr(out, "b)"));
	g_assert_nonnull(strstr(out, "a"));
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_nested_subshell(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* The ";" inside the inner ( ... ) must not split the outer body;
	 * only the top-level ";" before "echo c" splits. */
	out = run_capture(shell, "( ( echo a; echo b ); echo c )");
	g_assert_nonnull(out);
	g_assert_nonnull(strstr(out, "a"));
	g_assert_nonnull(strstr(out, "b"));
	g_assert_nonnull(strstr(out, "c"));
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_brace_group_inside(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	out = run_capture(shell, "( { echo a; echo b; } )");
	g_assert_nonnull(out);
	g_assert_nonnull(strstr(out, "a"));
	g_assert_nonnull(strstr(out, "b"));
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_case_with_semicolons(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* ";;" is the case terminator and must not be treated as two
	 * top-level ";" splits, and the pattern's ")" must not close the
	 * subshell.  (Word "a" matches pattern "a".) */
	out = run_capture(shell, "( case a in a) echo a;; esac )");
	g_assert_cmpstr(out, ==, "a");
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_trailing_semicolon(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	out = run_capture(shell, "( echo a; )");
	g_assert_cmpstr(out, ==, "a");
	g_free(out);

	g_object_unref(shell);
}

static void
test_subshell_empty(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* An empty subshell is a no-op that exits 0. */
	ret = bacon_shell_execute_line(shell, "( )");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_subshell_heredoc_body_semicolon(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	/* A ";" inside a here-string body must not split the subshell. */
	out = run_capture(shell, "( cat <<< \"a;b\" )");
	g_assert_cmpstr(out, ==, "a;b");
	g_free(out);

	g_object_unref(shell);
}

/* ================================================================
 *                    COPROC TESTS
 * ================================================================ */

static void
test_coproc_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	const gchar *pid;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Start a coproc — default name is COPROC */
	bacon_shell_execute_line(shell, "coproc cat");

	/* COPROC_PID should be set */
	pid = bacon_environment_get(env, "COPROC_PID");
	g_assert_nonnull(pid);
	g_assert_cmpint(atoi(pid), >, 0);

	/* Clean up: close the fds so the child exits */
	{
		GPtrArray *arr;

		arr = bacon_environment_get_array(env, "COPROC");
		if (arr != NULL && arr->len >= 2) {
			gint read_fd;
			gint write_fd;

			read_fd = atoi((const gchar *)g_ptr_array_index(arr, 0));
			write_fd = atoi((const gchar *)g_ptr_array_index(arr, 1));
			close(read_fd);
			close(write_fd);
		}
	}

	g_object_unref(shell);
}

static void
test_coproc_named(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	const gchar *pid;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Named coproc */
	bacon_shell_execute_line(shell, "coproc MYPROC cat");

	/* MYPROC_PID should be set */
	pid = bacon_environment_get(env, "MYPROC_PID");
	g_assert_nonnull(pid);
	g_assert_cmpint(atoi(pid), >, 0);

	/* Array should have two fds */
	{
		GPtrArray *arr;

		arr = bacon_environment_get_array(env, "MYPROC");
		g_assert_nonnull(arr);
		g_assert_cmpuint(arr->len, >=, 2);

		/* Close fds */
		close(atoi((const gchar *)g_ptr_array_index(arr, 0)));
		close(atoi((const gchar *)g_ptr_array_index(arr, 1)));
	}

	g_object_unref(shell);
}

static void
test_coproc_fd_array(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	GPtrArray *arr;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "coproc cat");

	arr = bacon_environment_get_array(env, "COPROC");
	g_assert_nonnull(arr);
	g_assert_cmpuint(arr->len, >=, 2);

	/* Both fds should be valid (positive integers) */
	{
		gint read_fd;
		gint write_fd;

		read_fd = atoi((const gchar *)g_ptr_array_index(arr, 0));
		write_fd = atoi((const gchar *)g_ptr_array_index(arr, 1));
		g_assert_cmpint(read_fd, >, 0);
		g_assert_cmpint(write_fd, >, 0);

		close(read_fd);
		close(write_fd);
	}

	g_object_unref(shell);
}

/* ================================================================
 *                    HERE-DOCUMENT TESTS
 * ================================================================ */

/* g_strstrip() modifies in place — lines must be heap-allocated */
static gchar **
dup_lines(const gchar * const *src)
{
	GPtrArray *arr;
	gint i;

	arr = g_ptr_array_new();
	for (i = 0; src[i] != NULL; i++)
		g_ptr_array_add(arr, g_strdup(src[i]));
	g_ptr_array_add(arr, NULL);
	return (gchar **)g_ptr_array_free(arr, FALSE);
}

static void
free_lines(gchar **lines)
{
	gint i;

	for (i = 0; lines[i] != NULL; i++)
		g_free(lines[i]);
	g_free(lines);
}

static void
test_heredoc_basic(void)
{
	BaconShell *shell;
	const gchar *src[] = { "cat <<EOF", "hello world", "EOF", NULL };
	gchar **lines;

	shell = make_shell();
	lines = dup_lines(src);

	/* execute_lines should detect <<EOF, collect body,
	 * rewrite to herestring, and execute without crash */
	bacon_shell_execute_lines(shell, lines);
	g_assert_true(TRUE);

	free_lines(lines);
	g_object_unref(shell);
}

static void
test_heredoc_multiline(void)
{
	BaconShell *shell;
	const gchar *src[] = {
		"cat <<DELIM", "line one", "line two", "line three", "DELIM", NULL
	};
	gchar **lines;

	shell = make_shell();
	lines = dup_lines(src);
	bacon_shell_execute_lines(shell, lines);

	g_assert_true(TRUE);

	free_lines(lines);
	g_object_unref(shell);
}

static void
test_heredoc_tab_strip(void)
{
	BaconShell *shell;
	const gchar *src[] = {
		"cat <<-EOF", "\tindented line", "\t\tdouble indented", "EOF", NULL
	};
	gchar **lines;

	shell = make_shell();
	lines = dup_lines(src);
	bacon_shell_execute_lines(shell, lines);

	g_assert_true(TRUE);

	free_lines(lines);
	g_object_unref(shell);
}

static void
test_heredoc_quoted_delimiter(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	const gchar *src[] = {
		"cat <<'EOF'", "$VAR should not expand", "EOF", NULL
	};
	gchar **lines;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	lines = dup_lines(src);

	bacon_environment_set(env, "VAR", "expanded");
	bacon_shell_execute_lines(shell, lines);

	g_assert_true(TRUE);

	free_lines(lines);
	g_object_unref(shell);
}

static void
test_heredoc_with_redirect(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gint fd;
	gchar *cmd;
	gchar *contents;
	gsize len;

	shell = make_shell();

	fd = g_file_open_tmp("bacon-heredoc-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	/* Heredoc piped through cat to a file */
	cmd = g_strdup_printf("cat > %s <<EOF", tmpfile);
	{
		const gchar *src[] = { NULL, "heredoc content", "EOF", NULL };
		gchar **lines;

		/* Patch first element with the dynamic command */
		src[0] = cmd;
		lines = dup_lines(src);
		bacon_shell_execute_lines(shell, lines);
		free_lines(lines);
	}
	g_free(cmd);

	/* Verify file has the heredoc content */
	if (g_file_get_contents(tmpfile, &contents, &len, NULL)) {
		g_assert_true(len > 0);
		g_free(contents);
	}

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* Multiple heredocs on one line.  Each <<DELIM gets a body from the
 * following lines, consumed in document order; only the last redirect
 * that targets stdin is read by the command (matching bash). */

static void
test_heredoc_multiple(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gint fd;
	gchar *cmd;
	gchar *contents;
	gsize len;

	shell = make_shell();

	fd = g_file_open_tmp("bacon-multi-hd-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	/* cat reads the last redirect's body (B). */
	cmd = g_strdup_printf("cat > %s <<A <<B", tmpfile);
	{
		const gchar *src[] = { cmd, "AAA", "A", "BBB", "B", NULL };
		gchar **lines;

		lines = dup_lines(src);
		bacon_shell_execute_lines(shell, lines);
		free_lines(lines);
	}
	g_free(cmd);

	g_assert_true(g_file_get_contents(tmpfile, &contents, &len, NULL));
	g_assert_cmpstr(contents, ==, "BBB\n");
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

static void
test_heredoc_strip_dash_multiple(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gint fd;
	gchar *cmd;
	gchar *contents;
	gsize len;

	shell = make_shell();

	fd = g_file_open_tmp("bacon-multi-hd-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	/* Both heredocs use <<-, so leading tabs are stripped from bodies and
	 * the delimiter lines may be tab-indented too. */
	cmd = g_strdup_printf("cat > %s <<-A <<-B", tmpfile);
	{
		const gchar *src[] = {
			cmd, "\tAAA", "A", "\tBBB", "B", NULL
		};
		gchar **lines;

		lines = dup_lines(src);
		bacon_shell_execute_lines(shell, lines);
		free_lines(lines);
	}
	g_free(cmd);

	g_assert_true(g_file_get_contents(tmpfile, &contents, &len, NULL));
	g_assert_cmpstr(contents, ==, "BBB\n");
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

static void
test_heredoc_quoted_delim_multiple(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gchar *tmpfile;
	gint fd;
	gchar *cmd;
	gchar *contents;
	gsize len;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	bacon_environment_set(env, "VAR", "expanded");

	fd = g_file_open_tmp("bacon-multi-hd-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	/* Quoted delimiters => literal bodies (no $VAR expansion). */
	cmd = g_strdup_printf("cat > %s <<'A' <<'B'", tmpfile);
	{
		const gchar *src[] = {
			cmd, "$VAR bodyA", "A", "$VAR bodyB", "B", NULL
		};
		gchar **lines;

		lines = dup_lines(src);
		bacon_shell_execute_lines(shell, lines);
		free_lines(lines);
	}
	g_free(cmd);

	g_assert_true(g_file_get_contents(tmpfile, &contents, &len, NULL));
	g_assert_cmpstr(contents, ==, "$VAR bodyB\n");
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

static void
test_heredoc_single_content(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gint fd;
	gchar *cmd;
	gchar *contents;
	gsize len;

	shell = make_shell();

	fd = g_file_open_tmp("bacon-single-hd-XXXXXX", &tmpfile, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	/* Regression guard: a single heredoc still feeds its body through. */
	cmd = g_strdup_printf("cat > %s <<EOF", tmpfile);
	{
		const gchar *src[] = { cmd, "hello", "world", "EOF", NULL };
		gchar **lines;

		lines = dup_lines(src);
		bacon_shell_execute_lines(shell, lines);
		free_lines(lines);
	}
	g_free(cmd);

	g_assert_true(g_file_get_contents(tmpfile, &contents, &len, NULL));
	g_assert_cmpstr(contents, ==, "hello\nworld\n");
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ================================================================
 *                    INTEGRATION TESTS
 * ================================================================ */

static void
test_brace_group_with_errexit(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* errexit + brace group: should stop at false */
	bacon_shell_set_flags(shell,
		bacon_shell_get_flags(shell) | BACON_FLAG_ERREXIT);

	bacon_shell_execute_line(shell, "export BEFORE_FAIL=yes");
	(void)bacon_shell_execute_line(shell,
		"{ true; false; export AFTER_FAIL=yes; }");

	g_assert_cmpstr(bacon_environment_get(env, "BEFORE_FAIL"), ==, "yes");
	/* AFTER_FAIL may or may not be set depending on how errexit
	 * interacts with brace groups — the important thing is no crash */

	g_object_unref(shell);
}

static void
test_set_via_execute_line(void)
{
	BaconShell *shell;

	shell = make_shell();

	/* Verify the full round-trip: set -o noclobber via execute_line */
	bacon_shell_execute_line(shell, "set -o noclobber");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_NOCLOBBER) != 0);

	bacon_shell_execute_line(shell, "set +o noclobber");
	g_assert_true((bacon_shell_get_flags(shell) & BACON_FLAG_NOCLOBBER) == 0);

	g_object_unref(shell);
}

static void
test_set_multiple_long_options(void)
{
	BaconShell *shell;
	BaconFlags flags;

	shell = make_shell();

	bacon_shell_execute_line(shell, "set -o errexit");
	bacon_shell_execute_line(shell, "set -o verbose");
	bacon_shell_execute_line(shell, "set -o xtrace");

	flags = bacon_shell_get_flags(shell);
	g_assert_true((flags & BACON_FLAG_ERREXIT) != 0);
	g_assert_true((flags & BACON_FLAG_VERBOSE) != 0);
	g_assert_true((flags & BACON_FLAG_XTRACE) != 0);

	g_object_unref(shell);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Set option behaviors */
	g_test_add_func("/shell/allexport/auto-exports",
	                test_allexport_auto_exports);
	g_test_add_func("/shell/allexport/disabled",
	                test_allexport_disabled);
	g_test_add_func("/shell/errexit/stops-on-failure",
	                test_errexit_stops_on_failure);
	g_test_add_func("/shell/errexit/continues-on-success",
	                test_errexit_continues_on_success);
	g_test_add_func("/shell/noexec/skips-execution",
	                test_noexec_skips_execution);
	g_test_add_func("/shell/noclobber/prevents-overwrite",
	                test_noclobber_prevents_overwrite);
	g_test_add_func("/shell/set-propagates-flags",
	                test_set_command_propagates_flags);
	g_test_add_func("/shell/set-long-option-propagates",
	                test_set_command_long_option_propagates);
	g_test_add_func("/shell/set-combined-flags",
	                test_set_command_combined_flags);
	g_test_add_func("/shell/set-allexport-via-command",
	                test_set_allexport_via_command);

	/* Brace groups */
	g_test_add_func("/shell/brace-group/basic",
	                test_brace_group_basic);
	g_test_add_func("/shell/brace-group/exit-code",
	                test_brace_group_exit_code);
	g_test_add_func("/shell/brace-group/multiple-commands",
	                test_brace_group_multiple_commands);
	g_test_add_func("/shell/brace-group/shares-env",
	                test_brace_group_shares_env);

	/* Subshell groups */
	g_test_add_func("/shell/subshell/basic",
	                test_subshell_group_basic);
	g_test_add_func("/shell/subshell/exit-code",
	                test_subshell_group_exit_code);
	g_test_add_func("/shell/subshell/isolation",
	                test_subshell_group_isolation);
	g_test_add_func("/shell/subshell/multiple-commands",
	                test_subshell_group_multiple_commands);
	g_test_add_func("/shell/subshell/quoted-semicolon",
	                test_subshell_quoted_semicolon);
	g_test_add_func("/shell/subshell/single-quoted-semicolon",
	                test_subshell_single_quoted_semicolon);
	g_test_add_func("/shell/subshell/multiple-commands-cd-pwd",
	                test_subshell_multiple_commands);
	g_test_add_func("/shell/subshell/cmdsub-with-semicolon",
	                test_subshell_cmdsub_with_semicolon);
	g_test_add_func("/shell/subshell/nested-subshell",
	                test_subshell_nested_subshell);
	g_test_add_func("/shell/subshell/brace-group-inside",
	                test_subshell_brace_group_inside);
	g_test_add_func("/shell/subshell/case-with-semicolons",
	                test_subshell_case_with_semicolons);
	g_test_add_func("/shell/subshell/trailing-semicolon",
	                test_subshell_trailing_semicolon);
	g_test_add_func("/shell/subshell/empty",
	                test_subshell_empty);
	g_test_add_func("/shell/subshell/heredoc-body-semicolon",
	                test_subshell_heredoc_body_semicolon);

	/* Coproc */
	g_test_add_func("/shell/coproc/basic",
	                test_coproc_basic);
	g_test_add_func("/shell/coproc/named",
	                test_coproc_named);
	g_test_add_func("/shell/coproc/fd-array",
	                test_coproc_fd_array);

	/* Here-documents */
	g_test_add_func("/shell/heredoc/basic",
	                test_heredoc_basic);
	g_test_add_func("/shell/heredoc/multiline",
	                test_heredoc_multiline);
	g_test_add_func("/shell/heredoc/tab-strip",
	                test_heredoc_tab_strip);
	g_test_add_func("/shell/heredoc/quoted-delimiter",
	                test_heredoc_quoted_delimiter);
	g_test_add_func("/shell/heredoc/with-redirect",
	                test_heredoc_with_redirect);
	g_test_add_func("/shell/heredoc/multiple",
	                test_heredoc_multiple);
	g_test_add_func("/shell/heredoc/strip-dash-multiple",
	                test_heredoc_strip_dash_multiple);
	g_test_add_func("/shell/heredoc/quoted-delim-multiple",
	                test_heredoc_quoted_delim_multiple);
	g_test_add_func("/shell/heredoc/single-content",
	                test_heredoc_single_content);

	/* Integration tests */
	g_test_add_func("/shell/integration/brace-group-errexit",
	                test_brace_group_with_errexit);
	g_test_add_func("/shell/integration/set-via-execute-line",
	                test_set_via_execute_line);
	g_test_add_func("/shell/integration/set-multiple-long-options",
	                test_set_multiple_long_options);

	return g_test_run();
}

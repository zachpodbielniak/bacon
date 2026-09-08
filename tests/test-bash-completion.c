/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Exercise installed Bash providers through Bacon and real Readline insertion.
 */
#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <readline/readline.h>
#include <string.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-tab-complete.h"

/* The provider must supply the candidate; native filenames cannot satisfy it. */
static void
test_git_recursive(void)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autoptr(GPtrArray) results = NULL;
	g_autofree gchar *bash = g_find_program_in_path("bash");
	g_autofree gchar *git = g_find_program_in_path("git");
	const gchar *line = "git submodule update --init --recu";

	/* These providers are optional at runtime, not library build dependencies. */
	if (bash == NULL || git == NULL ||
	    !g_file_test("/usr/share/bash-completion/bash_completion", G_FILE_TEST_IS_REGULAR) ||
	    !g_file_test("/usr/share/bash-completion/completions/git", G_FILE_TEST_IS_REGULAR)) {
		g_test_skip("Requires bash, bash-completion and the installed Git completion script");
		return;
	}

	results = bacon_tab_complete_generate(line, strlen(line), shell);
	g_assert_nonnull(results);
	g_assert_cmpuint(results->len, ==, 1);
	g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "--recursive ");
	bacon_tab_complete_init(shell);
	rl_replace_line(line, 1);
	rl_point = rl_end;
	rl_complete(1, '\t');
	g_assert_cmpstr(rl_line_buffer, ==, "git submodule update --init --recursive ");
	g_assert_cmpint(rl_point, ==, (gint)strlen(rl_line_buffer));
	g_assert_cmpint(rl_end, ==, rl_point);
	bacon_tab_complete_reset();
	rl_attempted_completion_function = NULL;
	rl_replace_line("", 1);
}

/* Each prefix must leave Git's provider at subcommand position. Exercise
 * Readline too: byte offsets must still refer to the original full line. */
static void
test_git_command_lists(void)
{
	const gchar *prefixes[] = {
		"git pull; ", "true&&", "false || ", "echo x | ", "echo x |& ",
		"true & ", "true\n", "echo ';'; ", "echo \\;; ",
		"echo \"$(echo ';')\"; ", "echo $(", "MODE='a b' ", "true; MODE=x ", NULL
	};
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	guint i;

	if (!g_file_test("/usr/share/bash-completion/completions/git", G_FILE_TEST_IS_REGULAR)) {
		g_test_skip("Requires installed Git Bash completion");
		return;
	}
	bacon_tab_complete_init(shell);
	for (i = 0; prefixes[i] != NULL; i++) {
		g_autofree gchar *line = g_strconcat(prefixes[i], "git comm", NULL);
		g_autofree gchar *expected = g_strconcat(prefixes[i], "git commit ", NULL);
		g_autoptr(GPtrArray) results = bacon_tab_complete_generate(line, strlen(line), shell);

		g_test_message("Completing %s", line);
		g_assert_nonnull(results);
		g_assert_cmpuint(results->len, ==, 1);
		g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "commit ");
		rl_replace_line(line, 1);
		rl_point = rl_end;
		rl_complete(1, '\t');
		g_assert_cmpstr(rl_line_buffer, ==, expected);
	}
	{
		const gchar *line = "true; git comm --help";
		guint cursor = (guint)strlen("true; git comm");
		g_autoptr(GPtrArray) results = bacon_tab_complete_generate(line, cursor, shell);

		/* Text to the right of the cursor must not become the current
		 * provider word or change its subcommand-completion position. */
		g_assert_nonnull(results);
		g_assert_cmpuint(results->len, ==, 1);
		g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "commit ");
	}
	bacon_tab_complete_reset();
	rl_attempted_completion_function = NULL;
	rl_replace_line("", 1);
}

/* Merely pressing Tab must never evaluate substitutions in a command
 * name while the bridge looks up a provider. The marker is a negative
 * oracle for the formerly unquoted Bash-script interpolation. */
static void
test_no_completion_execution(void)
{
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	g_autofree gchar *directory = g_dir_make_tmp("bacon-complete-XXXXXX", NULL);
	g_autofree gchar *marker = NULL;
	g_autofree gchar *line = NULL;
	g_autoptr(GPtrArray) results = NULL;

	g_assert_nonnull(directory);
	marker = g_build_filename(directory, "marker", NULL);
	/* Prove the marker oracle detects an existing file before testing
	 * its absence after completion. */
	g_assert_true(g_file_set_contents(marker, "control", -1, NULL));
	g_assert_true(g_file_test(marker, G_FILE_TEST_EXISTS));
	g_assert_cmpint(g_unlink(marker), ==, 0);
	line = g_strdup_printf("x`touch${IFS}%s` arg", marker);
	results = bacon_tab_complete_generate(line, strlen(line), shell);
	g_assert_false(g_file_test(marker, G_FILE_TEST_EXISTS));
	g_assert_cmpint(g_rmdir(directory), ==, 0);
}

int
main(int argc, char **argv)
{
	FILE *input;
	FILE *output;
	gint status;

	g_test_init(&argc, &argv, NULL);
	g_setenv("INPUTRC", "/dev/null", TRUE);
	input = tmpfile();
	output = tmpfile();
	g_assert_nonnull(input);
	g_assert_nonnull(output);
	rl_instream = input;
	rl_outstream = output;
	rl_initialize();
	rl_variable_bind("disable-completion", "off");
	g_test_add_func("/bash-completion/git-recursive", test_git_recursive);
	g_test_add_func("/bash-completion/git-command-lists", test_git_command_lists);
	g_test_add_func("/bash-completion/no-execution", test_no_completion_execution);
	status = g_test_run();
	rl_instream = stdin;
	rl_outstream = stdout;
	g_assert_cmpint(fclose(input), ==, 0);
	g_assert_cmpint(fclose(output), ==, 0);
	return status;
}

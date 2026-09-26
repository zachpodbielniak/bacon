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

/* git ls-files completes tracked paths, so native fallback cannot make this pass:
 * the candidates live in the index and are absent from the filesystem. */
static void
test_git_filename_quoting(void)
{
    const gchar *prefixes[] = { "ent", "entry\\ s", "'entry s", "\"entry s" };
    const gchar *expected[] = { "git ls-files -- entry\\ space ", "git ls-files -- entry\\ space ",
                               "git ls-files -- 'entry space' ", "git ls-files -- \"entry space\" " };
    g_autofree gchar *cwd = g_get_current_dir();
    g_autofree gchar *tmp = g_dir_make_tmp("bacon-git-complete-XXXXXX", NULL);
    g_autofree gchar *git = g_find_program_in_path("git");
    g_autofree gchar *bash = g_find_program_in_path("bash");
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    const gchar *setup[] = { "git", "-c", "init.templateDir=", "init", "-q", NULL };
    const gchar *add[] = { "git", "add", "--", "entry space", NULL };
    const gchar *remove[] = { "/bin/rm", "-r", "--", ".git", NULL };
    gint status;
    guint i;

    if (git == NULL || bash == NULL ||
        !g_file_test("/usr/share/bash-completion/completions/git", G_FILE_TEST_IS_REGULAR)) {
        g_test_skip("Requires installed Git Bash completion");
        g_assert_cmpint(g_rmdir(tmp), ==, 0);
        return;
    }
    g_assert_cmpint(g_chdir(tmp), ==, 0);
    g_assert_true(g_spawn_sync(NULL, (gchar **)setup, NULL, G_SPAWN_SEARCH_PATH,
                              NULL, NULL, NULL, NULL, &status, NULL));
    g_assert_cmpint(status, ==, 0);
    g_assert_true(g_file_set_contents("entry space", "", -1, NULL));
    g_assert_true(g_spawn_sync(NULL, (gchar **)add, NULL, G_SPAWN_SEARCH_PATH,
                              NULL, NULL, NULL, NULL, &status, NULL));
    g_assert_cmpint(status, ==, 0);
    g_assert_cmpint(g_unlink("entry space"), ==, 0);
    bacon_tab_complete_init(shell);
    for (i = 0; i < G_N_ELEMENTS(prefixes); i++) {
        g_autofree gchar *line = g_strconcat("git ls-files -- ", prefixes[i], NULL);
        g_autoptr(GPtrArray) results = bacon_tab_complete_generate(line, strlen(line), shell);

        g_assert_nonnull(results);
        g_assert_cmpuint(results->len, ==, 1);
        g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "entry space");
        rl_replace_line(line, 1);
        rl_point = rl_end;
        rl_complete(1, '\t');
        g_assert_cmpstr(rl_line_buffer, ==, expected[i]);
    }
    bacon_tab_complete_reset();
    rl_attempted_completion_function = NULL;
    rl_replace_line("", 1);
    /* Only this fixture's newly-created repository is removed. */
    g_assert_true(g_spawn_sync(NULL, (gchar **)remove, NULL, 0,
                              NULL, NULL, NULL, NULL, &status, NULL));
    g_assert_cmpint(status, ==, 0);
    g_assert_cmpint(g_chdir(cwd), ==, 0);
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
}

static void
test_provider_options(void)
{
    g_autofree gchar *tmp = g_dir_make_tmp("bacon-provider-XXXXXX", NULL);
    g_autofree gchar *directory = g_build_filename(tmp, "completions", NULL);
    g_autofree gchar *file = g_build_filename(directory, "bacon-test-provider", NULL);
    g_autofree gchar *old = g_strdup(g_getenv("BASH_COMPLETION_USER_DIR"));
    g_autofree gchar *bash = g_find_program_in_path("bash");
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    g_autoptr(GPtrArray) results = NULL;
    const gchar *line = "bacon-test-provider ent";

    if (bash == NULL ||
        !g_file_test("/usr/share/bash-completion/bash_completion", G_FILE_TEST_IS_REGULAR)) {
        g_test_skip("Requires bash-completion");
        g_assert_cmpint(g_rmdir(tmp), ==, 0);
        return;
    }
    g_assert_cmpint(g_mkdir(directory, 0700), ==, 0);
    g_assert_true(g_file_set_contents(file,
        "_bacon_test() { COMPREPLY=($'entry\\nline'); compopt +o nospace; }\n"
        "complete -o filenames -o nospace -F _bacon_test bacon-test-provider\n", -1, NULL));
    g_setenv("BASH_COMPLETION_USER_DIR", tmp, TRUE);
    results = bacon_tab_complete_generate(line, strlen(line), shell);
    g_assert_nonnull(results);
    g_assert_cmpuint(results->len, ==, 1);
    g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "entry\nline");
    bacon_tab_complete_init(shell);
    rl_replace_line(line, 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "bacon-test-provider entry'\n'line ");
    /* A non-filename provider without nospace must receive the normal space. */
    g_assert_true(g_file_set_contents(file,
        "_bacon_test() { COMPREPLY=(entry); }\n"
        "complete -F _bacon_test bacon-test-provider\n", -1, NULL));
    rl_replace_line(line, 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "bacon-test-provider entry ");
    bacon_tab_complete_reset();
    rl_attempted_completion_function = NULL;
    rl_replace_line("", 1);
    if (old != NULL)
        g_setenv("BASH_COMPLETION_USER_DIR", old, TRUE);
    else
        g_unsetenv("BASH_COMPLETION_USER_DIR");
    g_assert_cmpint(g_unlink(file), ==, 0);
    g_assert_cmpint(g_rmdir(directory), ==, 0);
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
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
	g_test_add_func("/bash-completion/git-filename-quoting", test_git_filename_quoting);
	g_test_add_func("/bash-completion/provider-options", test_provider_options);
	status = g_test_run();
	rl_instream = stdin;
	rl_outstream = stdout;
	g_assert_cmpint(fclose(input), ==, 0);
	g_assert_cmpint(fclose(output), ==, 0);
	return status;
}

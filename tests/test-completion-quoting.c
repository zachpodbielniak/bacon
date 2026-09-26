/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <readline/readline.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-tab-complete.h"

typedef struct {
    const gchar *name;
    const gchar *directory;
    const gchar *input;
    const gchar *expected;
} QuoteCase;

static gchar *completion_test_home;

static const QuoteCase cases[] = {
    { "quoted-command", "entry space", "'cd' ent", "'cd' entry\\ space/" },
    { "literal-tilde", "~/entry space", "cd '~/ent", "cd '~/entry space/'" },
    { "escaped-tilde", "~/entry space", "cd \\~/ent", "cd \\~/entry\\ space/" },
    { "newline", "entry\nline", "cd ent", "cd entry'\n'line/" },
    { "hash", "#entry", "cd \\#e", "cd \\#entry/" },
    { "history", "entry!bang", "cd ent", "cd entry\\!bang/" },
    { "nested", "entry space/child space", "cd entry\\ space/ch", "cd entry\\ space/child\\ space/" },
    { "nested-quoted", "entry space/child space", "cd 'entry space/ch", "cd 'entry space/child space/'" },
    { "continued-quote", "entry space/child space", "cd 'entry space/'ch", "cd entry\\ space/child\\ space/" },
    { "quoted-literal-dollar", "$HOME entry", "cd '$HOME", "cd '$HOME entry/'" },
    { "space", "entry space", "cd ent", "cd entry\\ space/" },
    { "tab", "entry\ttab", "cd ent", "cd entry\\\ttab/" },
    { "dollar", "entry$HOME", "cd ent", "cd entry\\$HOME/" },
    { "backtick", "entry`true`", "cd ent", "cd entry\\`true\\`/" },
    { "substitution", "entry$(true)", "cd ent", "cd entry\\$\\(true\\)/" },
    { "operators", "entry;|&<>()", "cd ent", "cd entry\\;\\|\\&\\<\\>\\(\\)/" },
    { "glob", "entry[*?]", "cd ent", "cd entry\\[\\*\\?\\]/" },
    { "braces", "entry{a,b}", "cd ent", "cd entry\\{a,b\\}/" },
    { "quotes", "entry'\"", "cd ent", "cd entry\\'\\\"/" },
    { "backslash", "entry\\name", "cd ent", "cd entry\\\\name/" },
    { "unicode", "entry café", "cd ent", "cd entry\\ café/" },
    { "escaped-prefix", "entry space", "cd entry\\ s", "cd entry\\ space/" },
    { "single-quote", "entry space", "cd 'entry s", "cd \'entry space/\'" },
    { "double-quote", "entry space", "cd \"entry s", "cd \"entry space/\"" },
    { "quoted-apostrophe", "entry's space", "cd 'entry", "cd \'entry\'\\\'\'s space/\'" },
    { "quoted-dollar", "entry$HOME", "cd \"entry", "cd \"entry\\$HOME/\"" },
    { "quoted-backslash", "entry\\name", "cd \"entry", "cd \"entry\\\\name/\"" },
    { "mixed-quote", "entry space", "cd en'try s", "cd en\'try space/\'" },
    { "closed-quote", "entry space", "cd 'entry s'", "cd entry\\ space/" },
    { "separator", "entry space", "true; cd ent", "true; cd entry\\ space/" }
};

static void
check_quote(gconstpointer data)
{
    const QuoteCase *test = data;
    g_autofree gchar *cwd = g_get_current_dir();
    g_autofree gchar *tmp = g_dir_make_tmp("bacon-quotes-XXXXXX", NULL);
    g_autofree gchar *path = g_build_filename(tmp, test->directory, NULL);
    g_autofree gchar *actual = NULL;
    g_autofree gchar *candidate = g_strconcat(test->directory, "/", NULL);
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    g_autoptr(GPtrArray) results = NULL;
    g_autofree gchar *line = NULL;

    g_assert_nonnull(tmp);
    g_assert_cmpint(g_chdir(tmp), ==, 0);
    g_assert_cmpint(g_mkdir_with_parents(test->directory, 0700), ==, 0);
    bacon_shell_register_default_builtins(shell);
    bacon_environment_unset(bacon_shell_get_environment(shell), "CDPATH");
    results = bacon_tab_complete_generate(test->input, strlen(test->input), shell);
    g_assert_nonnull(results);
    g_assert_cmpuint(results->len, ==, 1);
    g_assert_cmpstr(g_ptr_array_index(results, 0), ==, candidate);

    bacon_tab_complete_init(shell);
    rl_replace_line(test->input, 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, test->expected);
    g_assert_cmpint(rl_point, ==, rl_end);
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, test->expected);
    line = g_strdup(rl_line_buffer);
    /* Execute the exact buffer a user gets, through the real parser and cd. */
    g_assert_cmpint(bacon_shell_execute_line(shell, line), ==, 0);
    actual = g_get_current_dir();
    g_assert_cmpstr(actual, ==, path);
    bacon_tab_complete_reset();
    rl_attempted_completion_function = NULL;
    rl_replace_line("", 1);
    g_assert_cmpint(g_chdir(cwd), ==, 0);
    g_assert_cmpint(g_rmdir(path), ==, 0);
    {
        g_autofree gchar *parent = g_path_get_dirname(path);

        while (g_strcmp0(parent, tmp) != 0) {
            gchar *next = g_path_get_dirname(parent);

            g_assert_cmpint(g_rmdir(parent), ==, 0);
            g_free(parent);
            parent = next;
        }
    }
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
}

/* Exercise common-prefix insertion, cursor-in-middle replacement, native
 * argument completion, CDPATH and completed executable names in one fixture. */
static void
test_path_flows(void)
{
    g_autofree gchar *cwd = g_get_current_dir();
    g_autofree gchar *tmp = g_dir_make_tmp("bacon-complete-flows-XXXXXX", NULL);
    g_autofree gchar *old_path = g_strdup(g_getenv("PATH"));
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    g_autoptr(GPtrArray) results = NULL;
    g_autofree gchar *contents = NULL;
    const gchar *line;

    g_assert_cmpint(g_chdir(tmp), ==, 0);
    g_setenv("PATH", tmp, TRUE);
    bacon_shell_register_default_builtins(shell);
    bacon_environment_set(bacon_shell_get_environment(shell), "PATH", tmp);
    g_assert_cmpint(g_mkdir("entry one", 0700), ==, 0);
    g_assert_cmpint(g_mkdir("entry two", 0700), ==, 0);
    g_assert_cmpint(g_mkdir("remote", 0700), ==, 0);
    g_assert_cmpint(g_mkdir("remote/other space", 0700), ==, 0);
    g_assert_true(g_file_set_contents("program space$`{*", "#!/bin/sh\nexit 29\n", -1, NULL));
    g_assert_cmpint(g_chmod("program space$`{*", 0700), ==, 0);
    g_assert_true(g_file_set_contents("program-not-executable", "", -1, NULL));
    bacon_tab_complete_init(shell);

    rl_replace_line("cd ent", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd entry\\ ");
    rl_insert_text("o");
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd entry\\ one/");

    rl_replace_line("cd 'ent", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd 'entry '");
    rl_insert_text("o");
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd entry\\ one/");

    rl_replace_line("cd ent trailing", 1);
    rl_point = strlen("cd ent");
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd entry\\  trailing");
    g_assert_cmpint(rl_point, ==, strlen("cd entry\\ "));

    rl_replace_line("cd 'entry o' trailing", 1);
    rl_point = strlen("cd 'entry o");
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd 'entry one/' trailing");

    bacon_environment_set(bacon_shell_get_environment(shell), "CDPATH", "remote");
    rl_replace_line("cd oth", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd other\\ space/");
    g_assert_cmpint(bacon_shell_execute_line(shell, rl_line_buffer), ==, 0);
    g_assert_cmpint(g_chdir(tmp), ==, 0);
    /* cd excludes explicit dot paths from CDPATH; completion must agree. */
    results = bacon_tab_complete_generate("cd ./oth", strlen("cd ./oth"), shell);
    g_assert_null(results);

    line = "printf '%s' pro";
    rl_replace_line(line, 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    /* Argument completion includes both files, even the non-executable. */
    g_assert_cmpstr(rl_line_buffer, ==, "printf '%s' program");
    rl_insert_text("\\ ");
    rl_complete(1, '\t');
    rl_insert_text(" > out");
    g_assert_cmpint(bacon_shell_execute_line(shell, rl_line_buffer), ==, 0);
    g_assert_true(g_file_get_contents("out", &contents, NULL, NULL));
    g_assert_cmpstr(contents, ==, "program space$`{*");

    rl_replace_line("./pro", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "./program\\ space\\$\\`\\{\\*");
    g_assert_cmpint(bacon_shell_execute_line(shell, rl_line_buffer), ==, 29);

    rl_replace_line("pro", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "program\\ space\\$\\`\\{\\* ");
    g_assert_cmpint(bacon_shell_execute_line(shell, rl_line_buffer), ==, 29);

    bacon_tab_complete_reset();
    rl_attempted_completion_function = NULL;
    rl_replace_line("", 1);
    g_assert_cmpint(g_unlink("out"), ==, 0);
    g_assert_cmpint(g_unlink("program space$`{*"), ==, 0);
    g_assert_cmpint(g_unlink("program-not-executable"), ==, 0);
    g_assert_cmpint(g_rmdir("entry one"), ==, 0);
    g_assert_cmpint(g_rmdir("entry two"), ==, 0);
    g_assert_cmpint(g_rmdir("remote/other space"), ==, 0);
    g_assert_cmpint(g_rmdir("remote"), ==, 0);
    g_assert_cmpint(g_chdir(cwd), ==, 0);
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
    if (old_path != NULL)
        g_setenv("PATH", old_path, TRUE);
    else
        g_unsetenv("PATH");
}

static void
test_home_completion(void)
{
    g_autofree gchar *cwd = g_get_current_dir();
    g_autofree gchar *directory = g_build_filename(completion_test_home, "entry space", NULL);
    g_autofree gchar *actual = NULL;
    g_autoptr(BaconShell) shell = bacon_shell_new(0);

    g_assert_cmpstr(g_get_home_dir(), ==, completion_test_home);
    g_assert_cmpint(g_mkdir(directory, 0700), ==, 0);
    bacon_shell_register_default_builtins(shell);
    bacon_tab_complete_init(shell);
    rl_replace_line("cd ~/ent", 1);
    rl_point = rl_end;
    rl_complete(1, '\t');
    g_assert_cmpstr(rl_line_buffer, ==, "cd ~/entry\\ space/");
    g_assert_cmpint(bacon_shell_execute_line(shell, rl_line_buffer), ==, 0);
    actual = g_get_current_dir();
    g_assert_cmpstr(actual, ==, directory);
    bacon_tab_complete_reset();
    rl_attempted_completion_function = NULL;
    rl_replace_line("", 1);
    g_assert_cmpint(g_chdir(cwd), ==, 0);
    g_assert_cmpint(g_rmdir(directory), ==, 0);
}

int
main(int argc, char **argv)
{
    FILE *input;
    FILE *output;
    guint i;
    gint status;

    completion_test_home = g_dir_make_tmp("bacon-completion-home-XXXXXX", NULL);
    g_assert_nonnull(completion_test_home);
    g_setenv("HOME", completion_test_home, TRUE);
    g_test_init(&argc, &argv, NULL);
    g_setenv("INPUTRC", "/dev/null", TRUE);
    input = tmpfile();
    output = tmpfile();
    g_assert_nonnull(input);
    g_assert_nonnull(output);
    rl_instream = input;
    rl_outstream = output;
    rl_initialize();
    for (i = 0; i < G_N_ELEMENTS(cases); i++) {
        g_autofree gchar *name = g_strconcat("/completion-quoting/", cases[i].name, NULL);

        g_test_add_data_func(name, &cases[i], check_quote);
    }
    g_test_add_func("/completion-quoting/path-flows", test_path_flows);
    g_test_add_func("/completion-quoting/home", test_home_completion);
    status = g_test_run();
    rl_instream = stdin;
    rl_outstream = stdout;
    g_assert_cmpint(fclose(input), ==, 0);
    g_assert_cmpint(fclose(output), ==, 0);
    g_assert_cmpint(g_rmdir(completion_test_home), ==, 0);
    g_free(completion_test_home);
    return status;
}

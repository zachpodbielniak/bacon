/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Exact native candidates and real Readline insertion, without a terminal.
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <readline/readline.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-tab-complete.h"

typedef struct {
	const gchar *name;
	const gchar *command;
	const gchar *prefix;
	const gchar *candidate;
	const gchar *cdpath;
	gboolean absolute;
} CompletionCase;

/* CDPATH entries are relative to the private work directory, never the host. */
static const CompletionCase cases[] = {
	{ "file/bare-dir", "echo", "entry-d", "entry-dir/", NULL, FALSE },
	{ "file/dot-dir", "echo", "./entry-d", "./entry-dir/", NULL, FALSE },
	{ "file/parent-dir", "echo", "../work/entry-d", "../work/entry-dir/", NULL, FALSE },
	{ "file/nested-dir", "echo", "nested/entry-d", "nested/entry-dir/", NULL, FALSE },
	{ "file/absolute-dir", "echo", "entry-d", "entry-dir/", NULL, TRUE },
	{ "file/bare-file", "echo", "entry-f", "entry-file", NULL, FALSE },
	{ "file/nested-file", "echo", "nested/entry-f", "nested/entry-file", NULL, FALSE },
	{ "file/absolute-file", "echo", "entry-f", "entry-file", NULL, TRUE },
	{ "file/link-dir", "echo", "link-d", "link-dir/", NULL, FALSE },
	{ "file/link-file", "echo", "link-f", "link-file", NULL, FALSE },
	{ "file/nested-link-dir", "echo", "nested/link-d", "nested/link-dir/", NULL, FALSE },
	{ "file/nested-link-file", "echo", "nested/link-f", "nested/link-file", NULL, FALSE },
	{ "cd/bare-dir", "cd", "entry-d", "entry-dir/", NULL, FALSE },
	{ "cd/dot-dir", "cd", "./entry-d", "./entry-dir/", NULL, FALSE },
	{ "cd/parent-dir", "cd", "../work/entry-d", "../work/entry-dir/", NULL, FALSE },
	{ "cd/nested-dir", "cd", "nested/entry-d", "nested/entry-dir/", NULL, FALSE },
	{ "cd/absolute-dir", "cd", "entry-d", "entry-dir/", NULL, TRUE },
	{ "cd/link-dir", "cd", "link-d", "link-dir/", NULL, FALSE },
	{ "cd/nested-link-dir", "cd", "nested/link-d", "nested/link-dir/", NULL, FALSE },
	{ "cd/excludes-file", "cd", "entry-f", NULL, NULL, FALSE },
	{ "cd/excludes-link-file", "cd", "link-f", NULL, NULL, FALSE },
	{ "cd/excludes-nested-file", "cd", "nested/entry-f", NULL, NULL, FALSE },
	{ "cd/excludes-nested-link-file", "cd", "nested/link-f", NULL, NULL, FALSE },
	{ "cdpath/external", "cd", "remote-d", "remote-dir/", "../external", FALSE },
	{ "cdpath/external-nested", "cd", "remote-dir/ch", "remote-dir/child-dir/", "../external", FALSE },
	{ "cdpath/duplicates", "cd", "remote-d", "remote-dir/", "../external:../external", FALSE },
	{ "cdpath/duplicates-nested", "cd", "remote-dir/ch", "remote-dir/child-dir/", "../external:../external", FALSE },
	{ "cdpath/overlap", "cd", "entry-d", "entry-dir/", "../external", FALSE },
	{ "cdpath/overlap-nested", "cd", "nested/entry-d", "nested/entry-dir/", "../external:../external", FALSE },
	{ "cdpath/excludes-file", "cd", "entry-f", NULL, "../external", FALSE },
	{ "cdpath/excludes-link-file", "cd", "link-f", NULL, "../external", FALSE },
	{ "cdpath/dot", "cd", "entry-d", "entry-dir/", ".", FALSE },
	{ "cdpath/empty-entries", "cd", "entry-d", "entry-dir/", ":", FALSE },
	{ "cdpath/mixed-overlap", "cd", "entry-d", "entry-dir/", ".::../external:../external", FALSE },
	{ "cdpath/dot-nested", "cd", "nested/entry-d", "nested/entry-dir/", ".:.", FALSE },
	{ "cdpath/empty-nested", "cd", "nested/entry-d", "nested/entry-dir/", ":", FALSE }
};

/* Each row owns its filesystem and shell; reverse-order removal follows setup. */
static void
check_completion(gconstpointer data, gboolean insert)
{
	const CompletionCase *test = (const CompletionCase *)data;
	const gchar *dirs[] = { "work", "work/entry-dir", "work/nested",
		"work/nested/entry-dir", "external", "external/remote-dir",
		"external/remote-dir/child-dir", "external/entry-dir",
		"external/nested", "external/nested/entry-dir" };
	const gchar *bases[] = { "work", "work/nested", "external" };
	g_autofree gchar *old_cwd = g_get_current_dir();
	g_autofree gchar *old_path = g_strdup(g_getenv("PATH"));
	g_autofree gchar *tmp = g_dir_make_tmp("bacon-slash-XXXXXX", NULL);
	g_autofree gchar *work = NULL;
	g_autofree gchar *prefix = NULL;
	g_autofree gchar *candidate = NULL;
	g_autofree gchar *line = NULL;
	g_autoptr(BaconShell) shell = bacon_shell_new(0);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	guint i;

	g_assert_nonnull(tmp);
	g_assert_cmpint(g_chdir(tmp), ==, 0);
	for (i = 0; i < G_N_ELEMENTS(dirs); i++)
		g_assert_cmpint(g_mkdir(dirs[i], 0700), ==, 0);
	for (i = 0; i < G_N_ELEMENTS(bases); i++) {
		g_autofree gchar *file = g_build_filename(bases[i], "entry-file", NULL);
		g_autofree gchar *dir_link = g_build_filename(bases[i], "link-dir", NULL);
		g_autofree gchar *file_link = g_build_filename(bases[i], "link-file", NULL);

		g_assert_true(g_file_set_contents(file, "", 0, NULL));
		g_assert_cmpint(symlink("entry-dir", dir_link), ==, 0);
		g_assert_cmpint(symlink("entry-file", file_link), ==, 0);
	}
	work = g_build_filename(tmp, "work", NULL);
	g_assert_cmpint(g_chdir(work), ==, 0);
	/* No bash executable here: force native completion regardless of host specs. */
	g_setenv("PATH", work, TRUE);
	if (test->cdpath != NULL)
		bacon_environment_set(env, "CDPATH", test->cdpath);
	else
		bacon_environment_unset(env, "CDPATH");
	prefix = test->absolute ? g_strconcat(work, "/", test->prefix, NULL) :
		g_strdup(test->prefix);
	if (test->candidate != NULL)
		candidate = test->absolute ? g_strconcat(work, "/", test->candidate, NULL) :
			g_strdup(test->candidate);
	line = g_strconcat(test->command, " ", prefix, NULL);

	if (insert) {
		g_autofree gchar *expected = candidate != NULL ?
			g_strconcat(test->command, " ", candidate, NULL) : g_strdup(line);

		/* Exercise the installed hook and Readline's append logic, not a mock. */
		bacon_tab_complete_init(shell);
		rl_replace_line(line, 1);
		rl_point = rl_end;
		rl_complete(1, '\t');
		g_assert_cmpstr(rl_line_buffer, ==, expected);
		g_assert_cmpint(rl_point, ==, (gint)strlen(expected));
		g_assert_cmpint(rl_end, ==, rl_point);
		bacon_tab_complete_reset();
		rl_attempted_completion_function = NULL;
		rl_replace_line("", 1);
	} else {
		g_autoptr(GPtrArray) results = bacon_tab_complete_generate(line, strlen(line), shell);

		if (candidate == NULL) {
			g_assert_null(results);
		} else {
			/* Exact cardinality catches slashless/slashed CDPATH duplicates. */
			g_assert_nonnull(results);
			g_assert_cmpuint(results->len, ==, 1);
			g_assert_cmpstr(g_ptr_array_index(results, 0), ==, candidate);
		}
	}

	g_assert_cmpint(g_chdir(tmp), ==, 0);
	for (i = 0; i < G_N_ELEMENTS(bases); i++) {
		g_autofree gchar *file = g_build_filename(bases[i], "entry-file", NULL);
		g_autofree gchar *dir_link = g_build_filename(bases[i], "link-dir", NULL);
		g_autofree gchar *file_link = g_build_filename(bases[i], "link-file", NULL);

		g_assert_cmpint(g_unlink(dir_link), ==, 0);
		g_assert_cmpint(g_unlink(file_link), ==, 0);
		g_assert_cmpint(g_unlink(file), ==, 0);
	}
	for (i = G_N_ELEMENTS(dirs); i > 0; i--)
		g_assert_cmpint(g_rmdir(dirs[i - 1]), ==, 0);
	g_assert_cmpint(g_chdir(old_cwd), ==, 0);
	g_assert_cmpint(g_rmdir(tmp), ==, 0);
	if (old_path != NULL)
		g_setenv("PATH", old_path, TRUE);
	else
		g_unsetenv("PATH");
}

/* Keep raw and insertion assertions independently runnable on unfixed code. */
static void
test_candidates(gconstpointer data)
{
	check_completion(data, FALSE);
}

static void
test_insertion(gconstpointer data)
{
	check_completion(data, TRUE);
}

int
main(int argc, char **argv)
{
	FILE *input;
	FILE *output;
	guint i;
	gint status;

	g_test_init(&argc, &argv, NULL);
	/* Isolate inputrc, terminal output and Readline preferences from the user. */
	g_setenv("INPUTRC", "/dev/null", TRUE);
	input = tmpfile();
	output = tmpfile();
	g_assert_nonnull(input);
	g_assert_nonnull(output);
	rl_instream = input;
	rl_outstream = output;
	rl_initialize();
	rl_variable_bind("disable-completion", "off");
	rl_variable_bind("completion-ignore-case", "off");
	rl_variable_bind("mark-directories", "on");
	rl_variable_bind("mark-symlinked-directories", "on");
	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *raw = g_strconcat("/completion-slash/raw/", cases[i].name, NULL);
		g_autofree gchar *insert = g_strconcat("/completion-slash/readline/", cases[i].name, NULL);

		g_test_add_data_func(raw, &cases[i], test_candidates);
		g_test_add_data_func(insert, &cases[i], test_insertion);
	}
	status = g_test_run();
	rl_instream = stdin;
	rl_outstream = stdout;
	g_assert_cmpint(fclose(input), ==, 0);
	g_assert_cmpint(fclose(output), ==, 0);
	return status;
}

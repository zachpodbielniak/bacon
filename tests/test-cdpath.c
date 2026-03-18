/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-cdpath.c - Tests for cd CDPATH support and CDPATH-aware tab completion */

#define BACON_COMPILATION

#include <glib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../src/bacon-types.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-cd-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-exit-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-tab-complete.h"

/* ---- Helpers ---- */

static gchar *_original_dir = NULL;
static gchar *_tmpdir = NULL;

static void
setup_cdpath_dirs(void)
{
	gchar *subdir;

	_original_dir = g_get_current_dir();
	_tmpdir = g_dir_make_tmp("bacon-cdpath-XXXXXX", NULL);
	g_assert_nonnull(_tmpdir);

	/* Create directory structure:
	 * tmpdir/
	 *   projects/
	 *     alpha/
	 *       src/
	 *       docs/
	 *     beta/
	 *   workspace/
	 *     gamma/
	 */
	subdir = g_build_filename(_tmpdir, "projects", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "projects", "alpha", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "projects", "alpha", "src", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "projects", "alpha", "docs", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "projects", "beta", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "workspace", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);

	subdir = g_build_filename(_tmpdir, "workspace", "gamma", NULL);
	g_mkdir_with_parents(subdir, 0755);
	g_free(subdir);
}

static void
cleanup_cdpath_dirs(void)
{
	gchar *cmd;

	if (_original_dir != NULL) {
		chdir(_original_dir);
		g_free(_original_dir);
		_original_dir = NULL;
	}
	if (_tmpdir != NULL) {
		cmd = g_strdup_printf("rm -rf '%s'", _tmpdir);
		system(cmd);
		g_free(cmd);
		g_free(_tmpdir);
		_tmpdir = NULL;
	}
}

static BaconShell *
make_shell_with_cdpath(const gchar *cdpath)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = bacon_shell_new(0);
	env = bacon_shell_get_environment(shell);

	if (cdpath != NULL)
		bacon_environment_set(env, "CDPATH", cdpath);

	/* Register cd builtin */
	bacon_shell_register_builtin(shell, "cd",
		BACON_COMMAND(bacon_cd_command_new()));
	bacon_shell_register_builtin(shell, "export",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "exit",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXIT_COMMAND, NULL)));

	return shell;
}

static gboolean
results_contain(GPtrArray   *results,
                const gchar *text)
{
	guint i;

	if (results == NULL)
		return FALSE;
	for (i = 0; i < results->len; i++) {
		if (g_strcmp0(g_ptr_array_index(results, i), text) == 0)
			return TRUE;
	}
	return FALSE;
}

/* ==== cd CDPATH Tests ==== */

static void
test_cd_cdpath_basic(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gchar *cwd;
	gchar *expected;
	gchar *expected_real;
	gchar *cwd_real;
	gint ret;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);
	cd = bacon_cd_command_new();

	/* cd to /tmp first so we're not in the cdpath dir */
	chdir("/tmp");

	/* cd alpha should find alpha in CDPATH */
	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"alpha";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);

	cwd = g_get_current_dir();
	expected = g_build_filename(_tmpdir, "projects", "alpha", NULL);
	expected_real = realpath(expected, NULL);
	cwd_real = realpath(cwd, NULL);
	g_assert_cmpstr(cwd_real, ==, expected_real);
	free(expected_real);
	free(cwd_real);
	g_free(cwd);
	g_free(expected);

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_cd_cdpath_multiple_dirs(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gchar *cwd;
	gchar *expected;
	gchar *expected_real;
	gchar *cwd_real;
	gint ret;

	setup_cdpath_dirs();

	/* CDPATH with multiple directories separated by : */
	cdpath = g_strdup_printf("%s/workspace:%s/projects",
	                         _tmpdir, _tmpdir);
	shell = make_shell_with_cdpath(cdpath);
	cd = bacon_cd_command_new();

	chdir("/tmp");

	/* gamma is in workspace, not projects */
	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"gamma";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);

	cwd = g_get_current_dir();
	expected = g_build_filename(_tmpdir, "workspace", "gamma", NULL);
	expected_real = realpath(expected, NULL);
	cwd_real = realpath(cwd, NULL);
	g_assert_cmpstr(cwd_real, ==, expected_real);
	free(expected_real);
	free(cwd_real);
	g_free(cwd);
	g_free(expected);

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_cd_cdpath_not_found(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gint ret;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);
	cd = bacon_cd_command_new();

	chdir("/tmp");

	/* nonexistent directory should fail */
	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"nonexistent_dir_xyz_12345";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_cmpint(ret, ==, 1);
	g_assert_nonnull(error);
	g_clear_error(&error);

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_cd_cdpath_absolute_ignores_cdpath(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gchar *cwd;
	gint ret;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);
	cd = bacon_cd_command_new();

	/* Absolute path should not use CDPATH */
	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"/tmp";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);

	cwd = g_get_current_dir();
	g_assert_cmpstr(cwd, ==, "/tmp");
	g_free(cwd);

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_cd_cdpath_dot_prefix_ignores_cdpath(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gint ret;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);
	cd = bacon_cd_command_new();

	/* Change to tmpdir/projects first */
	chdir(_tmpdir);

	/* ./projects should use relative path, not CDPATH */
	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"./projects";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_cd_cdpath_updates_pwd_oldpwd(void)
{
	BaconCdCommand *cd;
	BaconShell *shell;
	BaconEnvironment *env;
	GError *error = NULL;
	gchar *cdpath;
	gchar *argv[3];
	gint ret;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);
	env = bacon_shell_get_environment(shell);
	cd = bacon_cd_command_new();

	chdir("/tmp");
	/* Pre-set PWD so we can verify OLDPWD */
	bacon_environment_set(env, "PWD", "/tmp");

	argv[0] = (gchar *)"cd";
	argv[1] = (gchar *)"alpha";
	argv[2] = NULL;

	ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, shell, &error);
	g_assert_no_error(error);
	g_assert_cmpint(ret, ==, 0);

	/* OLDPWD should be set to the previous directory */
	g_assert_nonnull(bacon_environment_get(env, "OLDPWD"));
	/* PWD should be set to the new directory */
	g_assert_nonnull(bacon_environment_get(env, "PWD"));

	g_free(cdpath);
	g_object_unref(cd);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

/* ==== CDPATH Tab Completion Tests ==== */

static void
test_tab_cd_cdpath_top_level(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	chdir("/tmp");

	/* "cd al" should complete to "alpha/" via CDPATH */
	results = bacon_tab_complete_generate("cd al", 5, shell);
	g_assert_nonnull(results);
	g_assert_true(results_contain(results, "alpha/"));
	g_ptr_array_unref(results);

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_multiple_matches(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	chdir("/tmp");

	/* "cd " with empty prefix should show all CDPATH dirs */
	results = bacon_tab_complete_generate("cd ", 3, shell);
	g_assert_nonnull(results);
	g_assert_true(results_contain(results, "alpha/"));
	g_assert_true(results_contain(results, "beta/"));
	g_ptr_array_unref(results);

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_deep_nested(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	chdir("/tmp");

	/* "cd alpha/" should complete subdirectories of alpha via CDPATH */
	results = bacon_tab_complete_generate("cd alpha/", 9, shell);
	g_assert_nonnull(results);
	g_assert_true(results_contain(results, "alpha/src/"));
	g_assert_true(results_contain(results, "alpha/docs/"));
	g_ptr_array_unref(results);

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_deep_partial(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	chdir("/tmp");

	/* "cd alpha/s" should complete to "alpha/src/" */
	results = bacon_tab_complete_generate("cd alpha/s", 10, shell);
	g_assert_nonnull(results);
	g_assert_true(results_contain(results, "alpha/src/"));
	g_ptr_array_unref(results);

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_no_cdpath(void)
{
	BaconShell *shell;
	GPtrArray *results;

	setup_cdpath_dirs();

	/* No CDPATH set */
	shell = make_shell_with_cdpath(NULL);

	chdir("/tmp");

	/* Should still work (just no CDPATH results) */
	results = bacon_tab_complete_generate("cd ", 3, shell);
	/* May have local dirs in /tmp, but shouldn't crash */
	if (results != NULL)
		g_ptr_array_unref(results);

	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_absolute_no_cdpath(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	/* Absolute path prefix should not use CDPATH */
	results = bacon_tab_complete_generate("cd /tmp/", 8, shell);
	/* Should complete local dirs in /tmp, not CDPATH dirs */
	if (results != NULL) {
		g_assert_false(results_contain(results, "alpha/"));
		g_ptr_array_unref(results);
	}

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_directories_only(void)
{
	BaconShell *shell;
	gchar *cdpath;
	gchar *test_file;
	GPtrArray *results;
	guint i;
	gboolean found_file = FALSE;

	setup_cdpath_dirs();

	cdpath = g_build_filename(_tmpdir, "projects", NULL);
	shell = make_shell_with_cdpath(cdpath);

	/* Create a regular file in projects/ */
	test_file = g_build_filename(_tmpdir, "projects", "README.md", NULL);
	g_file_set_contents(test_file, "test", -1, NULL);
	g_free(test_file);

	chdir("/tmp");

	/* cd should only complete directories, not files */
	results = bacon_tab_complete_generate("cd ", 3, shell);
	if (results != NULL) {
		for (i = 0; i < results->len; i++) {
			const gchar *r;

			r = g_ptr_array_index(results, i);
			if (g_strcmp0(r, "README.md") == 0)
				found_file = TRUE;
		}
		g_assert_false(found_file);
		g_ptr_array_unref(results);
	}

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

static void
test_tab_cd_cdpath_multiple_cdpath_dirs(void)
{
	BaconShell *shell;
	gchar *cdpath;
	GPtrArray *results;

	setup_cdpath_dirs();

	/* CDPATH with both projects and workspace */
	cdpath = g_strdup_printf("%s/projects:%s/workspace",
	                         _tmpdir, _tmpdir);
	shell = make_shell_with_cdpath(cdpath);

	chdir("/tmp");

	/* Should find dirs from both CDPATH entries */
	results = bacon_tab_complete_generate("cd ", 3, shell);
	g_assert_nonnull(results);
	g_assert_true(results_contain(results, "alpha/"));
	g_assert_true(results_contain(results, "gamma/"));
	g_ptr_array_unref(results);

	g_free(cdpath);
	g_object_unref(shell);
	cleanup_cdpath_dirs();
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* cd CDPATH */
	g_test_add_func("/cdpath/cd/basic",
	                test_cd_cdpath_basic);
	g_test_add_func("/cdpath/cd/multiple-dirs",
	                test_cd_cdpath_multiple_dirs);
	g_test_add_func("/cdpath/cd/not-found",
	                test_cd_cdpath_not_found);
	g_test_add_func("/cdpath/cd/absolute-ignores-cdpath",
	                test_cd_cdpath_absolute_ignores_cdpath);
	g_test_add_func("/cdpath/cd/dot-prefix-ignores",
	                test_cd_cdpath_dot_prefix_ignores_cdpath);
	g_test_add_func("/cdpath/cd/updates-pwd-oldpwd",
	                test_cd_cdpath_updates_pwd_oldpwd);

	/* CDPATH tab completion */
	g_test_add_func("/cdpath/tab/top-level",
	                test_tab_cd_cdpath_top_level);
	g_test_add_func("/cdpath/tab/multiple-matches",
	                test_tab_cd_cdpath_multiple_matches);
	g_test_add_func("/cdpath/tab/deep-nested",
	                test_tab_cd_cdpath_deep_nested);
	g_test_add_func("/cdpath/tab/deep-partial",
	                test_tab_cd_cdpath_deep_partial);
	g_test_add_func("/cdpath/tab/no-cdpath",
	                test_tab_cd_cdpath_no_cdpath);
	g_test_add_func("/cdpath/tab/absolute-no-cdpath",
	                test_tab_cd_cdpath_absolute_no_cdpath);
	g_test_add_func("/cdpath/tab/directories-only",
	                test_tab_cd_directories_only);
	g_test_add_func("/cdpath/tab/multiple-cdpath-dirs",
	                test_tab_cd_cdpath_multiple_cdpath_dirs);

	return g_test_run();
}

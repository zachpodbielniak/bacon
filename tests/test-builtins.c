/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-builtins.c - Tests for shell builtin commands */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../src/bacon-types.h"
#include "../src/interfaces/bacon-executable.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-cd-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-alias-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/commands/bacon-exit-command.h"
#include "../src/commands/bacon-type-command.h"

/* --- Test cases --- */

static void
test_cd_home(void)
{
    BaconCdCommand *cd;
    GError *error = NULL;
    gchar *original_dir;
    const gchar *home;
    gchar *cwd;
    gchar *home_real;
    gchar *cwd_real;
    gchar *argv[2];
    gint ret;

    home = g_getenv("HOME");
    if (home == NULL) {
        g_test_skip("HOME not set");
        return;
    }

    original_dir = g_get_current_dir();

    cd = bacon_cd_command_new();

    /* cd with no args should go to HOME */
    argv[0] = (gchar *)"cd";
    argv[1] = NULL;

    ret = bacon_command_run(BACON_COMMAND(cd), 1, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    cwd = g_get_current_dir();

    /* Use realpath to handle symlinks (e.g. /home -> /var/home) */
    home_real = realpath(home, NULL);
    cwd_real = realpath(cwd, NULL);
    g_assert_cmpstr(cwd_real, ==, home_real);
    free(home_real);
    free(cwd_real);
    g_free(cwd);

    /* Restore original directory */
    chdir(original_dir);
    g_free(original_dir);
    g_object_unref(cd);
}

static void
test_cd_path(void)
{
    BaconCdCommand *cd;
    GError *error = NULL;
    gchar *original_dir;
    gchar *cwd;
    gchar *argv[3];
    gint ret;

    original_dir = g_get_current_dir();

    cd = bacon_cd_command_new();

    /* cd /tmp should go to /tmp */
    argv[0] = (gchar *)"cd";
    argv[1] = (gchar *)"/tmp";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    cwd = g_get_current_dir();
    g_assert_cmpstr(cwd, ==, "/tmp");
    g_free(cwd);

    /* Restore original directory */
    chdir(original_dir);
    g_free(original_dir);
    g_object_unref(cd);
}

static void
test_cd_dash(void)
{
    BaconCdCommand *cd;
    GError *error = NULL;
    gchar *original_dir;
    gchar *cwd;
    gchar *argv[3];
    gint ret;

    original_dir = g_get_current_dir();

    cd = bacon_cd_command_new();

    /* First cd to /tmp */
    argv[0] = (gchar *)"cd";
    argv[1] = (gchar *)"/tmp";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Now cd to /var */
    argv[1] = (gchar *)"/var";
    ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* cd - should go back to /tmp */
    argv[1] = (gchar *)"-";
    ret = bacon_command_run(BACON_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    cwd = g_get_current_dir();
    g_assert_cmpstr(cwd, ==, "/tmp");
    g_free(cwd);

    /* Restore original directory */
    chdir(original_dir);
    g_free(original_dir);
    g_object_unref(cd);
}

static void
test_export(void)
{
    BaconExportCommand *exp;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;
    const gchar *val;

    exp = bacon_export_command_new();

    /* export FOO=bar */
    argv[0] = (gchar *)"export";
    argv[1] = (gchar *)"BACON_TEST_EXPORT_VAR=testvalue123";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(exp), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    val = g_getenv("BACON_TEST_EXPORT_VAR");
    g_assert_nonnull(val);
    g_assert_cmpstr(val, ==, "testvalue123");

    /* Clean up */
    g_unsetenv("BACON_TEST_EXPORT_VAR");
    g_object_unref(exp);
}

static void
test_alias(void)
{
    BaconAliasCommand *alias;
    BaconShell *shell;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    alias = bacon_alias_command_new();
    shell = bacon_shell_new(0);

    /* Define an alias */
    argv[0] = (gchar *)"alias";
    argv[1] = (gchar *)"ll=ls -la";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(alias), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Define another alias */
    argv[1] = (gchar *)"gs=git status";
    ret = bacon_command_run(BACON_COMMAND(alias), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Query existing alias (should succeed) */
    argv[1] = (gchar *)"ll";
    ret = bacon_command_run(BACON_COMMAND(alias), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Verify alias is on the shell */
    g_assert_cmpstr(bacon_shell_get_alias(shell, "ll"), ==, "ls -la");
    g_assert_cmpstr(bacon_shell_get_alias(shell, "gs"), ==, "git status");

    /* Query non-existent alias (should fail) */
    argv[1] = (gchar *)"nonexistent";
    ret = bacon_command_run(BACON_COMMAND(alias), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 1);

    g_object_unref(shell);
    g_object_unref(alias);
}

static void
test_exit(void)
{
    BaconExitCommand *ex;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    ex = bacon_exit_command_new();

    /* exit with code 42 */
    argv[0] = (gchar *)"exit";
    argv[1] = (gchar *)"42";
    argv[2] = NULL;

    /*
     * exit used to announce itself by setting a BACON_EXIT_REQUESTED
     * environment variable that nothing ever read, so `exit` in a
     * script stopped nothing.  It now stops the shell through
     * bacon_shell_quit(); with a NULL shell it must still just report
     * the status without crashing.
     */
    ret = bacon_command_run(BACON_COMMAND(ex), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 42);

    /* exit with no code */
    argv[1] = NULL;
    ret = bacon_command_run(BACON_COMMAND(ex), 1, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    g_unsetenv("BACON_EXIT_REQUESTED");
    g_object_unref(ex);
}

static void
test_exit_bad_arg(void)
{
    BaconExitCommand *ex;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    ex = bacon_exit_command_new();

    /* exit with non-numeric arg */
    argv[0] = (gchar *)"exit";
    argv[1] = (gchar *)"abc";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(ex), 2, argv, NULL, &error);
    g_assert_error(error, BACON_ERROR, BACON_ERROR_EXEC);
    g_assert_cmpint(ret, ==, 2);

    g_clear_error(&error);
    g_unsetenv("BACON_EXIT_REQUESTED");
    g_object_unref(ex);
}

static void
test_type_builtin(void)
{
    BaconTypeCommand *type_cmd;
    BaconShell *shell;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    type_cmd = bacon_type_command_new();

    /*
     * `type` asks the shell which builtins are registered.  It used to
     * compare against a hardcoded list of ten names, which had drifted
     * badly -- printf, mapfile and pushd were reported as external or
     * missing while the builtin is what actually runs.  With no shell
     * it can only see $PATH, so this test needs a real one.
     */
    shell = bacon_shell_new(0);
    bacon_shell_register_default_builtins(shell);

    /* "type cd" should identify cd as a builtin */
    argv[0] = (gchar *)"type";
    argv[1] = (gchar *)"cd";
    argv[2] = NULL;

    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type export" should identify export as a builtin */
    argv[1] = (gchar *)"export";
    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Builtins that the old hardcoded list omitted entirely. */
    argv[1] = (gchar *)"printf";
    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    argv[1] = (gchar *)"mapfile";
    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type ls" should find ls on PATH (usually /usr/bin/ls) */
    argv[1] = (gchar *)"ls";
    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, shell, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type nonexistent_cmd_xyz" should fail */
    argv[1] = (gchar *)"nonexistent_cmd_xyz_12345";
    ret = bacon_command_run(BACON_COMMAND(type_cmd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 1);

    g_object_unref(type_cmd);
    g_object_unref(shell);
}

static void
test_command_base_class(void)
{
    BaconCdCommand *cd;

    cd = bacon_cd_command_new();

    /* Verify base class methods work */
    g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(cd)), ==, "cd");
    g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(cd)));
    g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(cd)));

    /* Verify it implements BaconExecutable */
    g_assert_true(BACON_IS_EXECUTABLE(cd));

    g_object_unref(cd);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/builtins/cd-home",          test_cd_home);
    g_test_add_func("/builtins/cd-path",          test_cd_path);
    g_test_add_func("/builtins/cd-dash",          test_cd_dash);
    g_test_add_func("/builtins/export",           test_export);
    g_test_add_func("/builtins/alias",            test_alias);
    g_test_add_func("/builtins/exit",             test_exit);
    g_test_add_func("/builtins/exit-bad-arg",     test_exit_bad_arg);
    g_test_add_func("/builtins/type-builtin",     test_type_builtin);
    g_test_add_func("/builtins/command-base",     test_command_base_class);

    return g_test_run();
}

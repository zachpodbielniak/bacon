/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-builtins.c - Tests for shell builtin commands */

#define CRSH_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../src/crsh-types.h"
#include "../src/interfaces/crsh-executable.h"
#include "../src/commands/crsh-command.h"
#include "../src/commands/crsh-cd-command.h"
#include "../src/commands/crsh-export-command.h"
#include "../src/commands/crsh-alias-command.h"
#include "../src/commands/crsh-exit-command.h"
#include "../src/commands/crsh-type-command.h"

/* --- Test cases --- */

static void
test_cd_home(void)
{
    CrshCdCommand *cd;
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

    cd = crsh_cd_command_new();

    /* cd with no args should go to HOME */
    argv[0] = (gchar *)"cd";
    argv[1] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(cd), 1, argv, NULL, &error);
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
    CrshCdCommand *cd;
    GError *error = NULL;
    gchar *original_dir;
    gchar *cwd;
    gchar *argv[3];
    gint ret;

    original_dir = g_get_current_dir();

    cd = crsh_cd_command_new();

    /* cd /tmp should go to /tmp */
    argv[0] = (gchar *)"cd";
    argv[1] = (gchar *)"/tmp";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(cd), 2, argv, NULL, &error);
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
    CrshCdCommand *cd;
    GError *error = NULL;
    gchar *original_dir;
    gchar *cwd;
    gchar *argv[3];
    gint ret;

    original_dir = g_get_current_dir();

    cd = crsh_cd_command_new();

    /* First cd to /tmp */
    argv[0] = (gchar *)"cd";
    argv[1] = (gchar *)"/tmp";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Now cd to /var */
    argv[1] = (gchar *)"/var";
    ret = crsh_command_run(CRSH_COMMAND(cd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* cd - should go back to /tmp */
    argv[1] = (gchar *)"-";
    ret = crsh_command_run(CRSH_COMMAND(cd), 2, argv, NULL, &error);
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
    CrshExportCommand *exp;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;
    const gchar *val;

    exp = crsh_export_command_new();

    /* export FOO=bar */
    argv[0] = (gchar *)"export";
    argv[1] = (gchar *)"CRSH_TEST_EXPORT_VAR=testvalue123";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(exp), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    val = g_getenv("CRSH_TEST_EXPORT_VAR");
    g_assert_nonnull(val);
    g_assert_cmpstr(val, ==, "testvalue123");

    /* Clean up */
    g_unsetenv("CRSH_TEST_EXPORT_VAR");
    g_object_unref(exp);
}

static void
test_alias(void)
{
    CrshAliasCommand *alias;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    alias = crsh_alias_command_new();

    /* Define an alias */
    argv[0] = (gchar *)"alias";
    argv[1] = (gchar *)"ll=ls -la";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(alias), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Define another alias */
    argv[1] = (gchar *)"gs=git status";
    ret = crsh_command_run(CRSH_COMMAND(alias), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Query existing alias (should succeed) */
    argv[1] = (gchar *)"ll";
    ret = crsh_command_run(CRSH_COMMAND(alias), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* Query non-existent alias (should fail) */
    argv[1] = (gchar *)"nonexistent";
    ret = crsh_command_run(CRSH_COMMAND(alias), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 1);

    g_object_unref(alias);
}

static void
test_exit(void)
{
    CrshExitCommand *ex;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    ex = crsh_exit_command_new();

    /* exit with code 42 */
    argv[0] = (gchar *)"exit";
    argv[1] = (gchar *)"42";
    argv[2] = NULL;

    /* Clean up any previous exit request */
    g_unsetenv("CRSH_EXIT_REQUESTED");

    ret = crsh_command_run(CRSH_COMMAND(ex), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 42);

    /* Verify CRSH_EXIT_REQUESTED was set */
    g_assert_cmpstr(g_getenv("CRSH_EXIT_REQUESTED"), ==, "1");

    /* Clean up */
    g_unsetenv("CRSH_EXIT_REQUESTED");

    /* exit with no code */
    argv[1] = NULL;
    ret = crsh_command_run(CRSH_COMMAND(ex), 1, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    g_unsetenv("CRSH_EXIT_REQUESTED");
    g_object_unref(ex);
}

static void
test_exit_bad_arg(void)
{
    CrshExitCommand *ex;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    ex = crsh_exit_command_new();

    /* exit with non-numeric arg */
    argv[0] = (gchar *)"exit";
    argv[1] = (gchar *)"abc";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(ex), 2, argv, NULL, &error);
    g_assert_error(error, CRSH_ERROR, CRSH_ERROR_EXEC);
    g_assert_cmpint(ret, ==, 2);

    g_clear_error(&error);
    g_unsetenv("CRSH_EXIT_REQUESTED");
    g_object_unref(ex);
}

static void
test_type_builtin(void)
{
    CrshTypeCommand *type_cmd;
    GError *error = NULL;
    gchar *argv[3];
    gint ret;

    type_cmd = crsh_type_command_new();

    /* "type cd" should identify cd as a builtin */
    argv[0] = (gchar *)"type";
    argv[1] = (gchar *)"cd";
    argv[2] = NULL;

    ret = crsh_command_run(CRSH_COMMAND(type_cmd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type export" should identify export as a builtin */
    argv[1] = (gchar *)"export";
    ret = crsh_command_run(CRSH_COMMAND(type_cmd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type ls" should find ls on PATH (usually /usr/bin/ls) */
    argv[1] = (gchar *)"ls";
    ret = crsh_command_run(CRSH_COMMAND(type_cmd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 0);

    /* "type nonexistent_cmd_xyz" should fail */
    argv[1] = (gchar *)"nonexistent_cmd_xyz_12345";
    ret = crsh_command_run(CRSH_COMMAND(type_cmd), 2, argv, NULL, &error);
    g_assert_no_error(error);
    g_assert_cmpint(ret, ==, 1);

    g_object_unref(type_cmd);
}

static void
test_command_base_class(void)
{
    CrshCdCommand *cd;

    cd = crsh_cd_command_new();

    /* Verify base class methods work */
    g_assert_cmpstr(crsh_command_get_name(CRSH_COMMAND(cd)), ==, "cd");
    g_assert_nonnull(crsh_command_get_usage(CRSH_COMMAND(cd)));
    g_assert_nonnull(crsh_command_get_help(CRSH_COMMAND(cd)));

    /* Verify it implements CrshExecutable */
    g_assert_true(CRSH_IS_EXECUTABLE(cd));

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

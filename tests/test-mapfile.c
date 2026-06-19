/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-mapfile.c - Tests for the mapfile/readarray builtin.
 *
 * Input is fed from a temp file via mapfile's -u fd option (which avoids
 * touching the process-wide stdin).  Array results are inspected through
 * BaconEnvironment's indexed-array API.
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
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-mapfile-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	return bacon_shell_new(0);
}

/* Build an argv with variadic gchar* arguments terminated by NULL, run @cmd. */
static gint
run_cmd(BaconCommand *cmd, gpointer shell, ...)
{
	gchar *argv[32];
	va_list ap;
	gint argc;
	GError *error = NULL;
	gint ret;

	va_start(ap, shell);
	argc = 0;
	while (argc < 31) {
		gchar *arg;

		arg = va_arg(ap, gchar *);
		argv[argc] = arg;
		if (arg == NULL)
			break;
		argc++;
	}
	va_end(ap);

	ret = bacon_command_run(cmd, argc, argv, shell, &error);
	g_clear_error(&error);
	return ret;
}

/* Write @content to a fresh temp file and return an open, rewound fd for it.
 * The path is returned via @path_out for later unlinking. */
static gint
make_input_fd(const gchar *content, gchar **path_out)
{
	gchar *path;
	gint fd;
	gssize off;

	fd = g_file_open_tmp("bacon-mapfile-XXXXXX", &path, NULL);
	g_assert_cmpint(fd, >=, 0);

	if (content != NULL && *content != '\0') {
		off = write(fd, content, strlen(content));
		g_assert_cmpint(off, ==, (gssize)strlen(content));
	}
	lseek(fd, 0, SEEK_SET);

	*path_out = path;
	return fd;
}

/* ---- Tests ---- */

static void
test_mapfile_basic(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;
	gint ret;

	fd = make_input_fd("a\nb\nc\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	ret = run_cmd(BACON_COMMAND(mapfile), shell,
	              "mapfile", "-t", "-u", fd_str, "arr", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "arr"), ==, 3);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "arr", 0), ==, "a");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "arr", 1), ==, "b");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "arr", 2), ==, "c");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_readarray_alias(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;
	gint ret;

	/* readarray is the same command object as mapfile (registered as an
	 * alias); it must produce identical results. */
	fd = make_input_fd("x\ny\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	ret = run_cmd(BACON_COMMAND(mapfile), shell,
	              "readarray", "-t", "-u", fd_str, "ra", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "ra"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "ra", 0), ==, "x");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_from_heredoc(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* Heredoc-style: no trailing newline on the last line. */
	fd = make_input_fd("a\nb", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-u", fd_str, "h", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "h"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "h", 1), ==, "b");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_empty_input(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	fd = make_input_fd("", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-u", fd_str, "empty", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "empty"), ==, 0);

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_no_trim_newline(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* Without -t each element retains its trailing newline. */
	fd = make_input_fd("a\nb\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-u", fd_str, "nt", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "nt"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "nt", 0), ==, "a\n");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "nt", 1), ==, "b\n");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_with_count(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* -n 2 reads at most 2 lines. */
	fd = make_input_fd("a\nb\nc\nd\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-n", "2", "-u", fd_str,
	                        "c", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "c"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "c", 0), ==, "a");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "c", 1), ==, "b");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_skip(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* -s 1 discards the first line. */
	fd = make_input_fd("a\nb\nc\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-s", "1", "-u", fd_str,
	                        "sk", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "sk"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "sk", 0), ==, "b");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "sk", 1), ==, "c");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_array_append(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	GPtrArray *seed;
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* Pre-populate arr with two elements, then -O 2 appends new lines at
	 * index 2+, preserving the originals. */
	seed = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(seed, g_strdup("one"));
	g_ptr_array_add(seed, g_strdup("two"));
	bacon_environment_set_array(env, "ap", seed);
	g_ptr_array_unref(seed);

	fd = make_input_fd("three\nfour\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-O", "2", "-u", fd_str,
	                        "ap", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "ap"), ==, 4);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "ap", 0), ==, "one");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "ap", 1), ==, "two");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "ap", 2), ==, "three");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "ap", 3), ==, "four");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_origin_pads(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* No existing array; -O 2 pads indices 0..1 with empty strings. */
	fd = make_input_fd("a\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-O", "2", "-u", fd_str,
	                        "pad", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "pad"), ==, 3);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "pad", 0), ==, "");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "pad", 1), ==, "");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "pad", 2), ==, "a");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_default_array_name(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* No array name supplied -> default MAPFILE. */
	fd = make_input_fd("p\nq\n", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-u", fd_str, NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "MAPFILE"), ==, 2);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "MAPFILE", 0), ==, "p");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

static void
test_mapfile_large_input(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	GString *content;
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;
	guint i;

	content = g_string_new(NULL);
	for (i = 0; i < 1000; i++)
		g_string_append_printf(content, "line-%u\n", i);

	fd = g_file_open_tmp("bacon-mapfile-lg-XXXXXX", &path, NULL);
	{
		gssize off = write(fd, content->str, content->len);
		g_assert_cmpint(off, ==, (gssize)content->len);
	}
	lseek(fd, 0, SEEK_SET);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-u", fd_str, "big", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "big"), ==, 1000);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "big", 0), ==, "line-0");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "big", 999), ==, "line-999");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_string_free(content, TRUE);
	g_object_unref(mapfile);
}

static void
test_mapfile_custom_delim(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	BaconMapfileCommand *mapfile = bacon_mapfile_command_new();
	gchar *path = NULL;
	gchar fd_str[16];
	gint fd;

	/* -d : splits on colons. */
	fd = make_input_fd("a:b:c:", &path);
	g_snprintf(fd_str, sizeof(fd_str), "%d", fd);

	g_assert_cmpint(run_cmd(BACON_COMMAND(mapfile), shell,
	                        "mapfile", "-t", "-d", ":", "-u", fd_str,
	                        "dl", NULL), ==, 0);
	g_assert_cmpuint(bacon_environment_get_array_length(env, "dl"), ==, 3);
	g_assert_cmpstr(bacon_environment_get_array_element(env, "dl", 0), ==, "a");
	g_assert_cmpstr(bacon_environment_get_array_element(env, "dl", 2), ==, "c");

	close(fd);
	g_unlink(path);
	g_free(path);
	g_object_unref(mapfile);
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	g_test_add_func("/mapfile/basic",              test_mapfile_basic);
	g_test_add_func("/mapfile/readarray-alias",    test_mapfile_readarray_alias);
	g_test_add_func("/mapfile/from-heredoc",      test_mapfile_from_heredoc);
	g_test_add_func("/mapfile/empty-input",        test_mapfile_empty_input);
	g_test_add_func("/mapfile/no-trim-newline",    test_mapfile_no_trim_newline);
	g_test_add_func("/mapfile/with-count",         test_mapfile_with_count);
	g_test_add_func("/mapfile/skip",               test_mapfile_skip);
	g_test_add_func("/mapfile/array-append",       test_mapfile_array_append);
	g_test_add_func("/mapfile/origin-pads",        test_mapfile_origin_pads);
	g_test_add_func("/mapfile/default-array-name", test_mapfile_default_array_name);
	g_test_add_func("/mapfile/large-input",        test_mapfile_large_input);
	g_test_add_func("/mapfile/custom-delim",       test_mapfile_custom_delim);

	return g_test_run();
}
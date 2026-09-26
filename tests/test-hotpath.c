/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-hotpath.c - Regression tests for command-hash, expansion
 * fast paths, and environment set/get shortcuts.
 *
 * These paths exist to make lookup and expansion cheaper; they must
 * still match bash semantics (hash on first PATH search, flush on
 * PATH assignment, re-search a vanished hashed file, skip directories
 * on PATH, leave no-meta strings untouched, still expand $ ` <( ).
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <glib/gstdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-history.h"
#include "../src/core/bacon-builtins.h"
#include "../src/commands/bacon-command.h"
#include "../src/executables/bacon-external-command.h"
#include "../src/interfaces/bacon-executable.h"

typedef struct {
	BaconShell *shell;
	gchar *cwd;
	gchar *directory;
} HotpathFixture;

static GString *hash_out;

static void
hash_capture(const gchar *text)
{
	g_string_append(hash_out, text);
}

static void
write_exec(const gchar *path)
{
	g_assert_true(g_file_set_contents(path, "#!/bin/sh\nexit 0\n", -1, NULL));
	g_assert_cmpint(g_chmod(path, 0700), ==, 0);
}

static void
setup(HotpathFixture *fixture, gconstpointer data)
{
	(void)data;

	fixture->cwd = g_get_current_dir();
	fixture->directory = g_build_filename(fixture->cwd, "hotpath-XXXXXX", NULL);
	g_assert_nonnull(g_mkdtemp(fixture->directory));
	g_assert_cmpint(g_chdir(fixture->directory), ==, 0);
	g_assert_cmpint(g_mkdir("a", 0700), ==, 0);
	g_assert_cmpint(g_mkdir("b", 0700), ==, 0);
	write_exec("a/probe");
	write_exec("b/other");

	fixture->shell = bacon_shell_new(0);
	bacon_shell_register_default_builtins(fixture->shell);
	bacon_environment_set(bacon_shell_get_environment(fixture->shell),
	                      "PATH", "a:b");
}

static void
teardown(HotpathFixture *fixture, gconstpointer data)
{
	(void)data;

	g_object_unref(fixture->shell);
	g_unlink("a/probe");
	g_unlink("b/probe");
	g_unlink("b/other");
	g_unlink("cwd-tool");
	g_rmdir("a/probe");
	g_rmdir("a");
	g_rmdir("b");
	g_assert_cmpint(g_chdir(fixture->cwd), ==, 0);
	g_assert_cmpint(g_rmdir(fixture->directory), ==, 0);
	g_free(fixture->directory);
	g_free(fixture->cwd);
}

static const gchar *
resolved_path(BaconExecutable *exec)
{
	g_assert_true(BACON_IS_EXTERNAL_COMMAND(exec));
	return bacon_external_command_get_path(BACON_EXTERNAL_COMMAND(exec));
}

/* Lookup of a PATH command remembers the resolved file. */
static void
test_lookup_populates(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *exec;
	const gchar *hashed;

	(void)data;

	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 0);
	exec = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(exec);
	g_assert_cmpstr(resolved_path(exec), ==, "a/probe");

	hashed = bacon_shell_hash_lookup(fixture->shell, "probe");
	g_assert_cmpstr(hashed, ==, "a/probe");
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 1);
	g_object_unref(exec);
}

/* A second lookup returns the same path without needing a new search. */
static void
test_hash_hit(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *first;
	BaconExecutable *second;

	(void)data;

	first = bacon_shell_lookup_command(fixture->shell, "probe");
	second = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_cmpstr(resolved_path(first), ==, resolved_path(second));
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 1);
	g_object_unref(first);
	g_object_unref(second);
}

/* Assigning PATH flushes the table, matching bash. */
static void
test_path_change_flushes(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *exec;

	(void)data;

	exec = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(exec);
	g_object_unref(exec);
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 1);

	bacon_environment_set(bacon_shell_get_environment(fixture->shell),
	                      "PATH", "b");
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 0);
	g_assert_null(bacon_shell_hash_lookup(fixture->shell, "probe"));
}

/* A hashed file that disappeared is forgotten and PATH is walked again. */
static void
test_stale_re_searches(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *first;
	BaconExecutable *second;

	(void)data;

	first = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_cmpstr(resolved_path(first), ==, "a/probe");
	g_assert_cmpstr(bacon_shell_hash_lookup(fixture->shell, "probe"),
	                ==, "a/probe");
	g_object_unref(first);

	g_assert_cmpint(g_unlink("a/probe"), ==, 0);
	write_exec("b/probe");

	second = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(second);
	g_assert_cmpstr(resolved_path(second), ==, "b/probe");
	g_assert_cmpstr(bacon_shell_hash_lookup(fixture->shell, "probe"),
	                ==, "b/probe");
	g_object_unref(second);
}

/* Names containing / are checked as-is and never enter the table. */
static void
test_slash_not_cached(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *exec;

	(void)data;

	exec = bacon_shell_lookup_command(fixture->shell, "a/probe");
	g_assert_nonnull(exec);
	g_assert_cmpstr(resolved_path(exec), ==, "a/probe");
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 0);
	g_assert_null(bacon_shell_hash_lookup(fixture->shell, "probe"));
	g_assert_null(bacon_shell_hash_lookup(fixture->shell, "a/probe"));
	g_object_unref(exec);
}

/* hash with no args lists the shell table that lookup fills. */
static void
test_builtin_lists(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *exec;
	BaconCommand *hash;
	GPrintFunc prev;
	gchar *argv[2];
	gint ret;

	(void)data;

	exec = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(exec);
	g_object_unref(exec);

	hash = bacon_shell_get_builtin(fixture->shell, "hash");
	hash_out = g_string_new(NULL);
	prev = g_set_print_handler(hash_capture);
	argv[0] = (gchar *)"hash";
	argv[1] = NULL;
	ret = bacon_command_run(hash, 1, argv, fixture->shell, NULL);
	g_set_print_handler(prev);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(hash_out->str, ==, "probe=a/probe\n");
	g_string_free(hash_out, TRUE);
	hash_out = NULL;
}

/* hash -r forgets remembered paths; the next lookup still works. */
static void
test_hash_reset(HotpathFixture *fixture, gconstpointer data)
{
	BaconExecutable *exec;
	BaconCommand *hash;
	gchar *argv[3];
	gint ret;

	(void)data;

	exec = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(exec);
	g_object_unref(exec);
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 1);

	hash = bacon_shell_get_builtin(fixture->shell, "hash");
	argv[0] = (gchar *)"hash";
	argv[1] = (gchar *)"-r";
	argv[2] = NULL;
	ret = bacon_command_run(hash, 2, argv, fixture->shell, NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 0);

	exec = bacon_shell_lookup_command(fixture->shell, "probe");
	g_assert_nonnull(exec);
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 1);
	g_object_unref(exec);
}

/* hash NAME searches the shell PATH, not the process PATH. */
static void
test_hash_uses_shell_path(HotpathFixture *fixture, gconstpointer data)
{
	BaconCommand *hash;
	gchar *argv[3];
	gchar *host;
	gint ret;

	(void)data;

	host = g_find_program_in_path("probe");
	g_assert_null(host);

	hash = bacon_shell_get_builtin(fixture->shell, "hash");
	argv[0] = (gchar *)"hash";
	argv[1] = (gchar *)"probe";
	argv[2] = NULL;
	ret = bacon_command_run(hash, 2, argv, fixture->shell, NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_shell_hash_lookup(fixture->shell, "probe"),
	                ==, "a/probe");
}

/* An empty PATH entry means the current directory. */
static void
test_empty_path_entry(HotpathFixture *fixture, gconstpointer data)
{
	gchar *path;

	(void)data;

	write_exec("cwd-tool");
	bacon_environment_set(bacon_shell_get_environment(fixture->shell),
	                      "PATH", ":b");
	path = bacon_shell_find_in_path(fixture->shell, "cwd-tool");
	g_assert_nonnull(path);
	g_assert_true(g_str_has_suffix(path, "cwd-tool"));
	g_free(path);
	g_assert_cmpint(g_unlink("cwd-tool"), ==, 0);
}

/* A directory of the same name must not shadow a later binary. */
static void
test_skips_directory(HotpathFixture *fixture, gconstpointer data)
{
	gchar *path;

	(void)data;

	g_assert_cmpint(g_unlink("a/probe"), ==, 0);
	g_assert_cmpint(g_mkdir("a/probe", 0700), ==, 0);
	write_exec("b/probe");

	path = bacon_shell_find_in_path(fixture->shell, "probe");
	g_assert_cmpstr(path, ==, "b/probe");
	g_free(path);
}

/* Running the command through execute_line hashes it too. */
static void
test_execute_line_populates(HotpathFixture *fixture, gconstpointer data)
{
	gint rc;

	(void)data;

	rc = bacon_shell_execute_line(fixture->shell, "probe");
	g_assert_cmpint(rc, ==, 0);
	g_assert_cmpstr(bacon_shell_hash_lookup(fixture->shell, "probe"),
	                ==, "a/probe");
}

/* Unset PATH has no fallback, matching which and bash. */
static void
test_unset_path(HotpathFixture *fixture, gconstpointer data)
{
	gchar *path;

	(void)data;

	bacon_environment_unset(bacon_shell_get_environment(fixture->shell),
	                        "PATH");
	path = bacon_shell_find_in_path(fixture->shell, "probe");
	g_assert_null(path);
	g_assert_cmpuint(bacon_shell_hash_size(fixture->shell), ==, 0);
}

typedef struct {
	gint fires;
} EnvSignal;

static void
on_env_changed(BaconEnvironment *env,
               const gchar      *name,
               const gchar      *old_value,
               const gchar      *new_value,
               gpointer          user_data)
{
	EnvSignal *sig = user_data;

	(void)env;
	(void)name;
	(void)old_value;
	(void)new_value;
	sig->fires++;
}

static void
test_env_set_same_skips_signal(void)
{
	BaconEnvironment *env;
	EnvSignal sig;

	env = bacon_environment_new();
	sig.fires = 0;
	g_signal_connect(env, "variable-changed",
	                 G_CALLBACK(on_env_changed), &sig);

	bacon_environment_set(env, "FOO", "bar");
	g_assert_cmpint(sig.fires, ==, 1);
	g_assert_cmpstr(bacon_environment_get(env, "FOO"), ==, "bar");

	bacon_environment_set(env, "FOO", "bar");
	g_assert_cmpint(sig.fires, ==, 1);

	bacon_environment_set(env, "FOO", "baz");
	g_assert_cmpint(sig.fires, ==, 2);
	g_assert_cmpstr(bacon_environment_get(env, "FOO"), ==, "baz");

	g_object_unref(env);
}

static void
test_expand_no_meta_identity(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	BaconHistory *history;
	gchar *result;

	shell = bacon_shell_new(0);
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);
	history = bacon_shell_get_history(shell);

	result = bacon_parser_expand_variables(parser, "echo hello world", env);
	g_assert_cmpstr(result, ==, "echo hello world");
	g_free(result);

	result = bacon_parser_expand_variables(parser, "ls -la /tmp", env);
	g_assert_cmpstr(result, ==, "ls -la /tmp");
	g_free(result);

	bacon_environment_set(env, "HOME_TEST", "/home/test");
	result = bacon_parser_expand_variables(parser, "echo $HOME_TEST", env);
	g_assert_cmpstr(result, ==, "echo /home/test");
	g_free(result);

	result = bacon_parser_expand_tilde(parser, "echo hello");
	g_assert_cmpstr(result, ==, "echo hello");
	g_free(result);

	result = bacon_parser_expand_braces(parser, "echo hello");
	g_assert_cmpstr(result, ==, "echo hello");
	g_free(result);

	result = bacon_parser_expand_history(parser, "echo hello", history);
	g_assert_cmpstr(result, ==, "echo hello");
	g_free(result);

	g_object_unref(parser);
	g_object_unref(shell);
}

/* Process substitution is expansion without `$` or backticks; the
 * fast path must not skip it. */
static void
test_expand_procsub_not_skipped(void)
{
	BaconShell *shell;
	BaconParser *parser;
	BaconEnvironment *env;
	gchar *result;

	shell = bacon_shell_new(0);
	parser = bacon_parser_new(shell);
	env = bacon_shell_get_environment(shell);
	result = bacon_parser_expand_variables(parser, "<(echo hello)", env);
	g_assert_nonnull(result);
	g_assert_cmpstr(result, !=, "<(echo hello)");
	g_assert_true(g_str_has_prefix(result, "/dev/fd/")
	              || g_str_has_prefix(result, "/proc/self/fd/"));
	g_free(result);
	g_object_unref(parser);
	g_object_unref(shell);
}

static gboolean
names_contain(GPtrArray *names, const gchar *want)
{
	guint i;

	if (names == NULL)
		return FALSE;
	for (i = 0; i < names->len; i++) {
		if (g_strcmp0(g_ptr_array_index(names, i), want) == 0)
			return TRUE;
	}
	return FALSE;
}

/* Tab completion and "did you mean?" share this listing. */
static void
test_path_command_names(HotpathFixture *fixture, gconstpointer data)
{
	GPtrArray *names;

	(void)data;

	names = bacon_shell_list_path_commands(fixture->shell);
	g_assert_nonnull(names);
	g_assert_true(names_contain(names, "probe"));
	g_assert_true(names_contain(names, "other"));

	/* Second call is the same cached array. */
	g_assert_true(names == bacon_shell_list_path_commands(fixture->shell));

	bacon_environment_set(bacon_shell_get_environment(fixture->shell),
	                      "PATH", "b");
	names = bacon_shell_list_path_commands(fixture->shell);
	g_assert_false(names_contain(names, "probe"));
	g_assert_true(names_contain(names, "other"));
}

/* Empty PATH entries are cwd for lookup; the Tab listing must agree. */
static void
test_empty_path_entry_in_command_list(HotpathFixture *fixture,
                                      gconstpointer data)
{
	GPtrArray *names;

	(void)data;

	write_exec("cwd-tool");
	bacon_environment_set(bacon_shell_get_environment(fixture->shell),
	                      "PATH", ":b");
	names = bacon_shell_list_path_commands(fixture->shell);
	g_assert_true(names_contain(names, "cwd-tool"));
	g_assert_cmpint(g_unlink("cwd-tool"), ==, 0);
}

static void
test_consume_interrupt_idle(void)
{
	/* Nothing pending in a test process that never saw SIGINT. */
	g_assert_false(bacon_shell_consume_interrupt());
	g_assert_false(bacon_shell_consume_interrupt());
}

/* A cached absolute fallback must not hide the new cwd's command when
 * PATH contains a relative entry. Completion must follow the same change. */
static void
test_relative_path_chdir(HotpathFixture *fixture, gconstpointer data)
{
    g_autofree gchar *fallback = g_build_filename(fixture->directory, "b", NULL);
    g_autofree gchar *path = g_strconcat(":", fallback, NULL);
    g_autofree gchar *resolved = NULL;
    GPtrArray *names;

    (void)data;
    bacon_environment_set(bacon_shell_get_environment(fixture->shell), "PATH", path);
    resolved = bacon_shell_find_in_path(fixture->shell, "other");
    g_assert_true(g_str_has_prefix(resolved, fallback));
    names = bacon_shell_list_path_commands(fixture->shell);
    g_assert_cmpuint(names->len, ==, 1);
    g_assert_cmpstr(g_ptr_array_index(names, 0), ==, "other");
    write_exec("a/other");
    g_assert_cmpint(bacon_shell_execute_line(fixture->shell, "cd a"), ==, 0);
    g_clear_pointer(&resolved, g_free);
    resolved = bacon_shell_find_in_path(fixture->shell, "other");
    g_assert_cmpstr(resolved, ==, "./other");
    names = bacon_shell_list_path_commands(fixture->shell);
    g_assert_cmpuint(names->len, ==, 2);
    g_assert_cmpint(g_unlink("other"), ==, 0);
    g_assert_cmpint(bacon_shell_execute_line(fixture->shell, "cd .."), ==, 0);
    names = bacon_shell_list_path_commands(fixture->shell);
    g_assert_cmpuint(names->len, ==, 1);

    write_exec("cwd-tool");
    g_assert_cmpint(bacon_shell_execute_line(fixture->shell, "hash -r"), ==, 0);
    names = bacon_shell_list_path_commands(fixture->shell);
    g_assert_cmpuint(names->len, ==, 2);
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	g_test_add("/hotpath/hash/lookup-populates", HotpathFixture, NULL,
	           setup, test_lookup_populates, teardown);
	g_test_add("/hotpath/hash/hit", HotpathFixture, NULL,
	           setup, test_hash_hit, teardown);
	g_test_add("/hotpath/hash/path-change-flushes", HotpathFixture, NULL,
	           setup, test_path_change_flushes, teardown);
	g_test_add("/hotpath/hash/stale-re-searches", HotpathFixture, NULL,
	           setup, test_stale_re_searches, teardown);
	g_test_add("/hotpath/hash/slash-not-cached", HotpathFixture, NULL,
	           setup, test_slash_not_cached, teardown);
	g_test_add("/hotpath/hash/builtin-lists", HotpathFixture, NULL,
	           setup, test_builtin_lists, teardown);
	g_test_add("/hotpath/hash/reset", HotpathFixture, NULL,
	           setup, test_hash_reset, teardown);
	g_test_add("/hotpath/hash/uses-shell-path", HotpathFixture, NULL,
	           setup, test_hash_uses_shell_path, teardown);
	g_test_add("/hotpath/hash/empty-path-entry", HotpathFixture, NULL,
	           setup, test_empty_path_entry, teardown);
	g_test_add("/hotpath/hash/empty-path-entry-in-command-list",
	           HotpathFixture, NULL,
	           setup, test_empty_path_entry_in_command_list, teardown);
	g_test_add("/hotpath/hash/skips-directory", HotpathFixture, NULL,
	           setup, test_skips_directory, teardown);
	g_test_add("/hotpath/hash/execute-line-populates", HotpathFixture, NULL,
	           setup, test_execute_line_populates, teardown);
	g_test_add("/hotpath/hash/unset-path", HotpathFixture, NULL,
	           setup, test_unset_path, teardown);
	g_test_add_func("/hotpath/env/set-same-skips-signal",
	                test_env_set_same_skips_signal);
	g_test_add_func("/hotpath/expand/no-meta-identity",
	                test_expand_no_meta_identity);
	g_test_add_func("/hotpath/expand/procsub-not-skipped",
	                test_expand_procsub_not_skipped);
	g_test_add("/hotpath/hash/path-command-names", HotpathFixture, NULL,
	           setup, test_path_command_names, teardown);
	g_test_add_func("/hotpath/interrupt/consume-idle",
	                test_consume_interrupt_idle);

	g_test_add("/hotpath/hash/relative-path-chdir", HotpathFixture, NULL,
	           setup, test_relative_path_chdir, teardown);
	return g_test_run();
}

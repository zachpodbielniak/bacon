/* SPDX-License-Identifier: AGPL-3.0-or-later */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/commands/bacon-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"

typedef struct {
	BaconShell *shell;
	gchar *cwd;
	gchar *directory;
} WhichFixture;

static GString *captured_out;
static GString *captured_err;

/* Capture GLib output separately so success and diagnostic channels are tested. */
static void
capture_out(const gchar *text)
{
	g_string_append(captured_out, text);
}

static void
capture_err(const gchar *text)
{
	g_string_append(captured_err, text);
}

static void
assert_which(WhichFixture *fixture, const gchar *line, gint status,
			 const gchar *out, const gchar *err)
{
	g_auto(GStrv) argv = NULL;
	g_autoptr(GError) error = NULL;
	GPrintFunc old_out;
	GPrintFunc old_err;
	gint argc;
	gint result;
	BaconCommand *command;

	g_assert_true(g_shell_parse_argv(line, &argc, &argv, &error));
	g_assert_no_error(error);
	command = bacon_shell_get_builtin(fixture->shell, "which");
	g_assert_nonnull(command);
	captured_out = g_string_new(NULL);
	captured_err = g_string_new(NULL);
	old_out = g_set_print_handler(capture_out);
	old_err = g_set_printerr_handler(capture_err);
	result = bacon_command_run(command, argc, argv, fixture->shell, &error);
	g_set_print_handler(old_out);
	g_set_printerr_handler(old_err);
	g_assert_no_error(error);
	g_assert_cmpint(result, ==, status);
	g_assert_cmpstr(captured_out->str, ==, out);
	if (err != NULL)
		g_assert_cmpstr(captured_err->str, ==, err);
	else
		g_assert_true(g_str_has_prefix(captured_err->str, "which: "));
	g_string_free(captured_out, TRUE);
	g_string_free(captured_err, TRUE);
}

/* Keep temporary artifacts under the test's working directory. */
static void
setup(WhichFixture *fixture, gconstpointer data)
{
	const gchar *files[] = { "a/echo", "b/echo", "local-tool", "-tool", "noexec" };
	guint i;

	(void)data;
	fixture->cwd = g_get_current_dir();
	fixture->directory = g_build_filename(fixture->cwd, "which-test-XXXXXX", NULL);
	g_assert_nonnull(g_mkdtemp(fixture->directory));
	g_assert_cmpint(g_chdir(fixture->directory), ==, 0);
	g_assert_cmpint(g_mkdir("a", 0700), ==, 0);
	g_assert_cmpint(g_mkdir("b", 0700), ==, 0);
	for (i = 0; i < G_N_ELEMENTS(files); i++) {
		g_assert_true(g_file_set_contents(files[i], "#!/bin/sh\nexit 0\n", -1, NULL));
		g_assert_cmpint(g_chmod(files[i], i == 4 ? 0600 : 0700), ==, 0);
	}
	g_assert_cmpint(symlink("local-tool", "linked-tool"), ==, 0);
	g_assert_cmpint(symlink("../local-tool", "a/tool"), ==, 0);
	g_assert_cmpint(symlink("../local-tool", "b/tool"), ==, 0);
	g_assert_cmpint(symlink("missing", "broken-tool"), ==, 0);
	g_assert_cmpint(mkfifo("pipe-tool", 0700), ==, 0);
	fixture->shell = bacon_shell_new(0);
	bacon_shell_register_default_builtins(fixture->shell);
	bacon_environment_set(bacon_shell_get_environment(fixture->shell), "PATH", "a:b");
}

static void
teardown(WhichFixture *fixture, gconstpointer data)
{
	const gchar *files[] = { "a/echo", "b/echo", "local-tool", "-tool", "noexec",
		"linked-tool", "broken-tool", "pipe-tool", "a/tool", "b/tool" };
	guint i;

	(void)data;
	g_object_unref(fixture->shell);
	for (i = 0; i < G_N_ELEMENTS(files); i++)
		g_assert_cmpint(g_unlink(files[i]), ==, 0);
	g_assert_cmpint(g_rmdir("a"), ==, 0);
	g_assert_cmpint(g_rmdir("b"), ==, 0);
	g_assert_cmpint(g_chdir(fixture->cwd), ==, 0);
	g_assert_cmpint(g_rmdir(fixture->directory), ==, 0);
	g_free(fixture->directory);
	g_free(fixture->cwd);
}

/* One name occupies every supported namespace; querying must not execute it. */
static void
test_precedence(WhichFixture *fixture, gconstpointer data)
{
	(void)data;
	assert_which(fixture, "which echo", 0, "echo is a shell builtin\n", "");
	g_assert_cmpint(bacon_shell_execute_line(fixture->shell,
		"echo() { false; }"), ==, 0);
	g_assert_true(bacon_shell_has_function(fixture->shell, "echo"));
	g_assert_false(bacon_shell_has_function(fixture->shell, "missing"));
	assert_which(fixture, "which echo", 0, "echo is a shell function\n", "");
	bacon_shell_set_alias(fixture->shell, "echo", "false");
	assert_which(fixture, "which echo", 0, "echo is aliased to 'false'\n", "");
	assert_which(fixture, "which -a echo", 0,
		"echo is aliased to 'false'\necho is a shell function\n"
		"echo is a shell builtin\na/echo\nb/echo\n", "");
}

static void
test_path(WhichFixture *fixture, gconstpointer data)
{
	BaconEnvironment *env = bacon_shell_get_environment(fixture->shell);

	(void)data;
	assert_which(fixture, "which tool", 0, "a/tool\n", "");
	assert_which(fixture, "which -a tool", 0, "a/tool\nb/tool\n", "");
	assert_which(fixture, "which --all echo", 0,
		"echo is a shell builtin\na/echo\nb/echo\n", "");
	bacon_environment_set(env, "PATH", "a:a:b");
	assert_which(fixture, "which -a echo", 0,
		"echo is a shell builtin\na/echo\na/echo\nb/echo\n", "");
	/* No process-PATH fallback: even an ordinary host executable is absent. */
	assert_which(fixture, "which sh", 1, "", "which: sh: not found\n");
	bacon_environment_set(env, "PATH", "");
	assert_which(fixture, "which local-tool", 0, "./local-tool\n", "");
	bacon_environment_set(env, "PATH", ":a:");
	assert_which(fixture, "which -a local-tool", 0,
		"./local-tool\n./local-tool\n", "");
	bacon_environment_unset(env, "PATH");
	assert_which(fixture, "which local-tool sh echo", 1, "echo is a shell builtin\n",
		"which: local-tool: not found\nwhich: sh: not found\n");
	assert_which(fixture, "which ./local-tool", 0, "./local-tool\n", "");
}

static void
test_explicit_paths(WhichFixture *fixture, gconstpointer data)
{
	g_autofree gchar *line = NULL;
	g_autofree gchar *out = NULL;
	g_autofree gchar *quoted = NULL;

	(void)data;
	bacon_shell_set_alias(fixture->shell, "a/echo", "false");
	assert_which(fixture, "which -a a/echo ./linked-tool", 0,
		"a/echo\n./linked-tool\n", "");
	quoted = g_shell_quote(fixture->directory);
	line = g_strdup_printf("which %s/local-tool", quoted);
	out = g_strdup_printf("%s/local-tool\n", fixture->directory);
	assert_which(fixture, line, 0, out, "");
	assert_which(fixture, "which ./a ./noexec ./broken-tool ./pipe-tool ./missing", 1, "",
		"which: ./a: not found\nwhich: ./noexec: not found\n"
		"which: ./broken-tool: not found\nwhich: ./pipe-tool: not found\n"
		"which: ./missing: not found\n");
	bacon_environment_set(bacon_shell_get_environment(fixture->shell), "PATH", ".");
	assert_which(fixture, "which a noexec broken-tool pipe-tool linked-tool", 1,
		"./linked-tool\n", "which: a: not found\nwhich: noexec: not found\n"
		"which: broken-tool: not found\nwhich: pipe-tool: not found\n");
}

static void
test_errors(WhichFixture *fixture, gconstpointer data)
{
	(void)data;
	assert_which(fixture, "which", 2, "",
		"which: usage: which [-a] [--] name [name ...]\n");
	assert_which(fixture, "which -a --", 2, "",
		"which: usage: which [-a] [--] name [name ...]\n");
	assert_which(fixture, "which --unknown echo", 2, "", NULL);
	assert_which(fixture, "which -z", 2, "", NULL);
	assert_which(fixture, "which '' echo missing pwd", 1,
		"echo is a shell builtin\npwd is a shell builtin\n",
		"which: : not found\nwhich: missing: not found\n");
	bacon_environment_set(bacon_shell_get_environment(fixture->shell), "PATH", ".");
	assert_which(fixture, "which -- -tool", 0, "./-tool\n", "");
	assert_which(fixture, "which echo -tool", 0,
		"echo is a shell builtin\n./-tool\n", "");
}

static void
test_help_license(WhichFixture *fixture, gconstpointer data)
{
	BaconCommand *command = bacon_shell_get_builtin(fixture->shell, "which");
	g_autofree gchar *help = NULL;

	(void)data;
	help = g_strdup_printf("Usage: %s\n%s\n", bacon_command_get_usage(command),
		bacon_command_get_help(command));
	g_assert_nonnull(g_strstr_len(help, -1, "Examples:"));
	assert_which(fixture, "which -h", 0, help, "");
	assert_which(fixture, "which --help", 0, help, "");
	assert_which(fixture, "which --license", 0,
		"which (bacon): GNU Affero General Public License version 3 or later\n"
		"SPDX-License-Identifier: AGPL-3.0-or-later\n"
		"https://www.gnu.org/licenses/agpl-3.0.html\n", "");
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add("/which/precedence", WhichFixture, NULL, setup, test_precedence, teardown);
	g_test_add("/which/path", WhichFixture, NULL, setup, test_path, teardown);
	g_test_add("/which/explicit-paths", WhichFixture, NULL, setup, test_explicit_paths, teardown);
	g_test_add("/which/errors", WhichFixture, NULL, setup, test_errors, teardown);
	g_test_add("/which/help-license", WhichFixture, NULL, setup, test_help_license, teardown);
	return g_test_run();
}

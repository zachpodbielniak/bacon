/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* Exercise real readline dispatch, not execute_line()'s separate C compiler.
 * The CLI treats piped stdin as a script even with -i, so call run() in an
 * exec-based GTest subprocess with file-backed stdin and a bounded lifetime.
 */
#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include "../src/core/bacon-shell.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-exit-command.h"

typedef struct {
	const gchar *path;
	const gchar *input;
	const gchar *output;
	gboolean continuation;
	gboolean error;
	gboolean script;
} ReplCase;

static const ReplCase cases[] = {
	{
		"/c-repl/shell-option-terminator",
		"cat -- /dev/null\n"
		"cat --show-ends /dev/null\n"
		"echo SHELL:options-ok\n",
		"*\nSHELL:options-ok\n*",
		FALSE, FALSE, FALSE
	},
	{
		"/c-repl/string-across-shell-commands",
		"gchar *name=\"hello\";\n"
		"g_print(\"VALUE:%s\\n\", name);\n"
		"echo SHELL:first\n"
		"g_print(\"VALUE:%s\\n\", name);\n"
		"echo SHELL:second\n"
		"g_print(\"VALUE:%s\\n\", name);\n",
		"*\nVALUE:hello\n*\nSHELL:first\n*\nVALUE:hello\n*\nSHELL:second\n*\nVALUE:hello\n*",
		FALSE, FALSE, FALSE
	},
	{
		"/c-repl/mutation-runtime-initializer-no-replay",
		"gint count=0;\n"
		"gchar *owned=g_strdup_printf(\"item-%d\", ++count);\n"
		"count++;\n"
		"echo SHELL:break\n"
		"g_print(\"VALUE:%d:%s\\n\", count, owned);\n"
		"count=2;\n"
		"++count;\n"
		"g_print(\"VALUE:%d:%s\\n\", count, owned);\n"
		"g_free(owned);\n"
		"owned=NULL;\n"
		"g_print(\"VALUE:%d:%d\\n\", count, owned == NULL);\n",
		"*\nSHELL:break\n*\nVALUE:2:item-1\n*\nVALUE:3:item-1\n*\nVALUE:3:1\n*",
		FALSE, FALSE, FALSE
	},
	{
		"/c-repl/error-recovery",
		"gint count=7;\n"
		"g_print(\"%d\\n\", bacon_repl_undefined_identifier);\n"
		"echo STATUS:$?\n"
		"count++;\n"
		"g_print(\"VALUE:%d\\n\", count);\n",
		"*\nSTATUS:1\n*\nVALUE:8\n*",
		FALSE, TRUE, FALSE
	},
	{
		"/c-repl/multiline-completion",
		"gchar *name =\n"
		"g_strdup(\"multi\");\n"
		"g_print(\"VALUE:%s\\n\",\n"
		"name);\n"
		"if (name != NULL) {\n"
		"g_print(\"BLOCK:%s\\n\", name);\n"
		"}\n"
		"echo SHELL:after\n"
		"g_print(\"VALUE:%s\\n\", name);\n"
		"g_free(name);\n",
		"*\nVALUE:multi\n*\nBLOCK:multi\n*\nSHELL:after\n*\nVALUE:multi\n*",
		TRUE, FALSE, FALSE
	},
	{
		"/c-repl/no-interactive-pipe-or-redirection",
		"gint count=9;\n"
		"g_print(\"bad\\n\"); | cat\n"
		"echo PIPE:$?\n"
		"g_print(\"bad\\n\"); > repl-output\n"
		"echo REDIRECT:$?\n"
		"g_print(\"VALUE:%d\\n\", count);\n",
		"*\nPIPE:1\n*\nREDIRECT:1\n*\nVALUE:9\n*",
		FALSE, TRUE, FALSE
	},
	{
		"/c-repl/script-regions-remain-separate",
		"gint count=1;\n"
		"g_print(\"VALUE:%d\\n\", count);\n"
		"echo SHELL:break\n"
		"gint count=2;\n"
		"g_print(\"VALUE:%d\\n\", count);\n",
		"*VALUE:1\nSHELL:break\nVALUE:2\n*",
		FALSE, FALSE, TRUE
	}
};

/* Remove only the private sandbox, without following any symlinks. */
static void
remove_sandbox(const gchar *path)
{
	if (g_file_test(path, G_FILE_TEST_IS_DIR) &&
		!g_file_test(path, G_FILE_TEST_IS_SYMLINK)) {
		g_autoptr(GDir) dir = NULL;
		const gchar *name;

		dir = g_dir_open(path, 0, NULL);
		g_assert_nonnull(dir);
		while ((name = g_dir_read_name(dir)) != NULL) {
			g_autofree gchar *child = g_build_filename(path, name, NULL);

			remove_sandbox(child);
		}
		g_assert_cmpint(g_rmdir(path), ==, 0);
	} else {
		g_assert_cmpint(g_unlink(path), ==, 0);
	}
}

/* Environment isolation happens before exec, before GLib caches HOME/XDG.
 * Cleanup precedes trap assertions so even a crash or timeout is cleaned up.
 */
static void
test_repl(gconstpointer data)
{
	const ReplCase *test = (const ReplCase *)data;
	g_autofree gchar *sandbox = NULL;

	if (g_test_subprocess()) {
		g_autoptr(BaconShell) shell = NULL;
		g_autofree gchar *input_path = NULL;
		g_autofree gchar *input = NULL;

		g_assert_cmpint(g_chdir(g_getenv("HOME")), ==, 0);
		input_path = g_build_filename(g_getenv("HOME"), "input", NULL);
		input = g_strconcat(test->input, "exit 0\n", NULL);
		g_assert_true(g_file_set_contents(input_path, input, -1, NULL));
		g_assert_nonnull(freopen(input_path, "r", stdin));
		shell = bacon_shell_new(BACON_FLAG_INTERACTIVE);
		bacon_shell_register_builtin(shell, "echo",
			BACON_COMMAND(bacon_echo_command_new()));
		bacon_shell_register_builtin(shell, "exit",
			BACON_COMMAND(bacon_exit_command_new()));
		if (test->script) {
			g_auto(GStrv) lines = g_strsplit(test->input, "\n", -1);

			bacon_shell_execute_lines(shell, lines);
			bacon_shell_shutdown(shell);
		} else {
			bacon_shell_run(shell);
		}
		g_assert_cmpint(bacon_shell_get_last_exit_code(shell), ==, 0);
		g_assert_false(g_file_test("repl-output", G_FILE_TEST_EXISTS));
		return;
	}

	sandbox = g_dir_make_tmp("bacon-c-repl-XXXXXX", NULL);
	g_assert_nonnull(sandbox);
	g_setenv("HOME", sandbox, TRUE);
	g_setenv("XDG_CACHE_HOME", sandbox, TRUE);
	g_setenv("XDG_CONFIG_HOME", sandbox, TRUE);
	g_setenv("XDG_DATA_HOME", sandbox, TRUE);
	g_setenv("XDG_STATE_HOME", sandbox, TRUE);
	g_setenv("INPUTRC", "/dev/null", TRUE);
	g_setenv("HISTFILE", "/dev/null", TRUE);
	g_setenv("TERM", "dumb", TRUE);
	g_setenv("PS1", "REPL> ", TRUE);
	g_setenv("EDITOR", "emacs", TRUE);
	g_setenv("VISUAL", "emacs", TRUE);
	g_unsetenv("BACON_ARGS");
	g_test_trap_subprocess(NULL, 60 * G_USEC_PER_SEC, 0);
	remove_sandbox(sandbox);
	g_test_trap_assert_passed();
	g_test_trap_assert_stdout(test->output);
	if (test->continuation)
		g_test_trap_assert_stdout("*  ... *");
	else
		g_test_trap_assert_stdout_unmatched("*  ... *");
	if (test->error)
		g_test_trap_assert_stderr("*bacon: C evaluation failed:*");
	else
		g_test_trap_assert_stderr("");
	g_test_trap_assert_stderr_unmatched("*command not found*");
	g_test_trap_assert_stderr_unmatched("*Did you mean*");
	g_test_trap_assert_stdout_unmatched("*command not found*");
	g_test_trap_assert_stdout_unmatched("*Did you mean*");
}

/* Makefile wildcard discovery includes this suite without new build rules. */
int
main(int argc, char **argv)
{
	guint i;

	g_test_init(&argc, &argv, NULL);
	for (i = 0; i < G_N_ELEMENTS(cases); i++)
		g_test_add_data_func(cases[i].path, &cases[i], test_repl);
	return g_test_run();
}

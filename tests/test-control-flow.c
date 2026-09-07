/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-control-flow.c - Tests for shell control flow:
 *   if/elif/else/fi, for/do/done, while/until/do/done,
 *   case/esac, shell functions
 *
 * Tests exercise these via bacon_shell_execute_line() which handles
 * compound command detection and execution.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-cd-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-exit-command.h"
#include "../src/commands/bacon-test-command.h"
#include "../src/commands/bacon-set-command.h"
#include "../src/commands/bacon-command-command.h"
#include "../src/commands/bacon-exec-command.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);

	/* Register builtins needed for control flow testing */
	bacon_shell_register_builtin(shell, "cd",
		BACON_COMMAND(bacon_cd_command_new()));
	bacon_shell_register_builtin(shell, "echo",
		BACON_COMMAND(bacon_echo_command_new()));
	bacon_shell_register_builtin(shell, "export",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "exit",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXIT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "test",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "[",
		BACON_COMMAND(bacon_test_command_new()));
	bacon_shell_register_builtin(shell, "set",
		BACON_COMMAND(g_object_new(BACON_TYPE_SET_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "command",
		BACON_COMMAND(bacon_command_command_new()));
	bacon_shell_register_builtin(shell, "exec",
		BACON_COMMAND(bacon_exec_command_new()));

	return shell;
}

/* ==== If/Elif/Else/Fi ==== */

static void
test_if_true_branch(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"if true; then export BACON_IF_TEST=yes; fi");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_IF_TEST"),
	                ==, "yes");

	g_object_unref(shell);
}

static void
test_if_false_branch(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"if false; then export BACON_IF2=yes; else export BACON_IF2=no; fi");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_IF2"), ==, "no");

	g_object_unref(shell);
}

static void
test_if_elif(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"if false; then export BACON_ELIF=first; "
		"elif true; then export BACON_ELIF=second; "
		"else export BACON_ELIF=third; fi");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ELIF"),
	                ==, "second");

	g_object_unref(shell);
}

static void
test_if_false_no_else(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* If condition is false and no else, nothing should happen */
	ret = bacon_shell_execute_line(shell,
		"if false; then export BACON_NOELSE=yes; fi");
	(void)ret;
	g_assert_null(bacon_environment_get(env, "BACON_NOELSE"));

	g_object_unref(shell);
}

/* ==== For Loop ==== */

static void
test_for_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* For loop should iterate and set LAST to the last value */
	ret = bacon_shell_execute_line(shell,
		"for i in a b c; do export BACON_FOR_LAST=$i; done");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_LAST"),
	                ==, "c");

	g_object_unref(shell);
}

static void
test_for_single_item(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"for x in only; do export BACON_FOR_SINGLE=$x; done");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_SINGLE"),
	                ==, "only");

	g_object_unref(shell);
}

static void
test_for_multiple_words(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* For loop with several words, verify all iterations ran */
	ret = bacon_shell_execute_line(shell,
		"for x in alpha beta gamma; do export BACON_FOR_MULTI=$x; done");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_MULTI"),
	                ==, "gamma");

	g_object_unref(shell);
}

/* ==== For Loop — empty list & edge cases ==== */

static void
test_for_empty_list_semicolon(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* `for x in ; do ...; done` — the documented gotcha: the ";" before
	 * "do" used to become a spurious iteration with x=";".  Now the loop
	 * body must not run at all. */
	ret = bacon_shell_execute_line(shell,
		"for x in ; do export BACON_FOR_EMPTY=\"$BACON_FOR_EMPTY<$x>\"; done");
	g_assert_cmpint(ret, ==, 0);
	g_assert_null(bacon_environment_get(env, "BACON_FOR_EMPTY"));

	g_object_unref(shell);
}

static void
test_for_empty_list_no_space(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"for x in; do export BACON_FOR_EMPTY2=\"$BACON_FOR_EMPTY2<$x>\"; done");
	g_assert_null(bacon_environment_get(env, "BACON_FOR_EMPTY2"));

	g_object_unref(shell);
}

static void
test_for_empty_list_multi_semicolon(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Defensive: stacked separators still produce no iterations. */
	bacon_shell_execute_line(shell,
		"for x in ; ; do export BACON_FOR_EMPTY3=ran; done");
	g_assert_null(bacon_environment_get(env, "BACON_FOR_EMPTY3"));

	g_object_unref(shell);
}

static void
test_for_leading_semicolon(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* A leading ";" before the items is stripped; the items iterate. */
	bacon_shell_execute_line(shell,
		"for x in ; a b; do export BACON_FOR_LEAD=\"$BACON_FOR_LEAD<$x>\"; done");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_LEAD"),
	                ==, "<a><b>");

	g_object_unref(shell);
}

static void
test_for_whitespace_only_list(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"for x in    ; do export BACON_FOR_WS=ran; done");
	g_assert_null(bacon_environment_get(env, "BACON_FOR_WS"));

	g_object_unref(shell);
}

static void
test_for_normal_still_works(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Regression guard: the trailing ";" separator must not cling to
	 * the last word, and all three items iterate. */
	ret = bacon_shell_execute_line(shell,
		"for x in a b c; do export BACON_FOR_NORM=\"$BACON_FOR_NORM<$x>\"; done");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_NORM"),
	                ==, "<a><b><c>");

	g_object_unref(shell);
}

static void
test_for_item_containing_semicolon_in_quotes(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* A quoted ";" is part of an item, not a separator; surrounding
	 * quotes are stripped so the value is a;b, not "a;b". */
	bacon_shell_execute_line(shell,
		"for x in \"a;b\" \"c\"; do export BACON_FOR_Q=\"$BACON_FOR_Q<$x>\"; done");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_Q"),
	                ==, "<a;b><c>");

	g_object_unref(shell);
}

/* ==== While Loop ==== */

static void
test_while_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Use a counter via external command to limit iterations.
	 * We test that while loops work at all by checking exit code. */
	ret = bacon_shell_execute_line(shell,
		"while false; do export BACON_WHILE=ran; done");
	(void)ret;
	/* false condition -> body never runs */
	g_assert_null(bacon_environment_get(env, "BACON_WHILE"));

	g_object_unref(shell);
}

/* ==== Until Loop ==== */

static void
test_until_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* until true -> body never runs (condition is true from start) */
	ret = bacon_shell_execute_line(shell,
		"until true; do export BACON_UNTIL=ran; done");
	(void)ret;
	g_assert_null(bacon_environment_get(env, "BACON_UNTIL"));

	g_object_unref(shell);
}

/* ==== Case ==== */

static void
test_case_basic(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"case hello in "
		"hello) export BACON_CASE=matched;; "
		"*) export BACON_CASE=default;; "
		"esac");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE"),
	                ==, "matched");

	g_object_unref(shell);
}

static void
test_case_default(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"case nomatch in "
		"hello) export BACON_CASE2=hello;; "
		"*) export BACON_CASE2=default;; "
		"esac");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE2"),
	                ==, "default");

	g_object_unref(shell);
}

static void
test_case_glob_pattern(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"case file.txt in "
		"*.txt) export BACON_CASE3=txt;; "
		"*.c) export BACON_CASE3=c;; "
		"esac");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE3"),
	                ==, "txt");

	g_object_unref(shell);
}

static void
test_case_pipe_pattern(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	ret = bacon_shell_execute_line(shell,
		"case yes in "
		"yes|y|Y) export BACON_CASE4=affirm;; "
		"no|n|N) export BACON_CASE4=deny;; "
		"esac");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE4"),
	                ==, "affirm");

	g_object_unref(shell);
}

static void
test_case_no_match(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* No matching pattern and no default */
	bacon_shell_execute_line(shell,
		"case zzz in "
		"aaa) export BACON_CASE5=a;; "
		"bbb) export BACON_CASE5=b;; "
		"esac");
	g_assert_null(bacon_environment_get(env, "BACON_CASE5"));

	g_object_unref(shell);
}

/* ==== Shell Functions ==== */

static void
test_function_define_and_call(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Define a function */
	ret = bacon_shell_execute_line(shell,
		"greet() { export BACON_FUNC=hello; }");
	g_assert_cmpint(ret, ==, 0);

	/* Call the function */
	ret = bacon_shell_execute_line(shell, "greet");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FUNC"),
	                ==, "hello");

	g_object_unref(shell);
}

static void
test_function_with_args(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Define a function that uses $1 */
	ret = bacon_shell_execute_line(shell,
		"setvar() { export BACON_FUNC_ARG=$1; }");
	g_assert_cmpint(ret, ==, 0);

	/* Call with argument */
	ret = bacon_shell_execute_line(shell, "setvar myvalue");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FUNC_ARG"),
	                ==, "myvalue");

	g_object_unref(shell);
}

static void
test_function_overwrite(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* Define, then redefine */
	bacon_shell_execute_line(shell,
		"myfunc() { export BACON_OVERWRITE=first; }");
	bacon_shell_execute_line(shell,
		"myfunc() { export BACON_OVERWRITE=second; }");

	ret = bacon_shell_execute_line(shell, "myfunc");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_OVERWRITE"),
	                ==, "second");

	g_object_unref(shell);
}

/* ==== Variable Assignment ==== */

static void
test_var_assignment(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "MYVAR=testvalue");
	g_assert_cmpstr(bacon_environment_get(env, "MYVAR"),
	                ==, "testvalue");

	g_object_unref(shell);
}

static void
test_var_assignment_with_spaces(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "SPACEY=\"hello world\"");
	g_assert_cmpstr(bacon_environment_get(env, "SPACEY"),
	                ==, "hello world");

	g_object_unref(shell);
}

/* ==== Execute Line Basics ==== */

static void
test_execute_simple_command(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "true");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell, "false");
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(shell);
}

static void
test_execute_empty_line(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "");
	g_assert_cmpint(ret, ==, 0);

	ret = bacon_shell_execute_line(shell, "   ");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_execute_comment(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "# this is a comment");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

static void
test_execute_semicolon_sequence(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"export BACON_SEQ1=a; export BACON_SEQ2=b");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_SEQ1"), ==, "a");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_SEQ2"), ==, "b");

	g_object_unref(shell);
}

/* ==== Shell Flags via execute_line ==== */

static void
test_execute_last_exit_code(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "true");
	g_assert_cmpint(bacon_shell_get_last_exit_code(shell), ==, 0);

	ret = bacon_shell_execute_line(shell, "false");
	g_assert_cmpint(bacon_shell_get_last_exit_code(shell), !=, 0);

	(void)ret;

	g_object_unref(shell);
}

/* ---- main ---- */


/* ==== Multi-line compounds through bacon_shell_execute_lines() ====
 *
 * The script-file and piped-stdin path splits input on newlines.  It
 * used to feed each line to bacon_shell_execute_line() on its own, so a
 * natural multi-line `for`/`if`/`while`/`case` was dispatched one
 * keyword at a time ("command not found: for", then "do", then "done")
 * while the single-line `;`-joined form worked.  An if/else even ran
 * both branches and leaked the else arm into the C compiler.
 *
 * These drive execute_lines() directly.  Note it strips each line in
 * place, so the arrays must be writable copies.
 */

static void
run_lines(BaconShell *shell, const gchar * const *src)
{
	gchar **lines;
	guint n;
	guint i;

	for (n = 0; src[n] != NULL; n++)
		;

	lines = g_new0(gchar *, n + 1);
	for (i = 0; i < n; i++)
		lines[i] = g_strdup(src[i]);

	bacon_shell_execute_lines(shell, lines);
	g_strfreev(lines);
}

static void
test_multiline_for(void)
{
	static const gchar * const src[] = {
		"for i in one two three; do",
		"    export BACON_ML_FOR=$i",
		"done",
		"export BACON_ML_FOR_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	/* Body ran on each iteration, last value wins. */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_FOR"),
	                ==, "three");
	/* The compound closed, so the following line still executed. */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_FOR_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

static void
test_multiline_if_true_branch(void)
{
	static const gchar * const src[] = {
		"if true; then",
		"    export BACON_ML_IFT_THEN=yes",
		"else",
		"    export BACON_ML_IFT_ELSE=yes",
		"fi",
		"export BACON_ML_IFT_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_IFT_THEN"),
	                ==, "yes");
	/* Both branches used to run. */
	g_assert_null(bacon_environment_get(env, "BACON_ML_IFT_ELSE"));
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_IFT_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

static void
test_multiline_if_else_branch(void)
{
	static const gchar * const src[] = {
		"if false; then",
		"    export BACON_ML_IFE_THEN=yes",
		"else",
		"    export BACON_ML_IFE_ELSE=yes",
		"fi",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_null(bacon_environment_get(env, "BACON_ML_IFE_THEN"));
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_IFE_ELSE"),
	                ==, "yes");

	g_object_unref(shell);
}

static void
test_multiline_while(void)
{
	static const gchar * const src[] = {
		"while test -f /nonexistent-bacon-test-path; do",
		"    export BACON_ML_WHILE=ran",
		"done",
		"export BACON_ML_WHILE_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	/* Condition false from the start: body never runs ... */
	g_assert_null(bacon_environment_get(env, "BACON_ML_WHILE"));
	/* ... but `done` must not have been dispatched as a command. */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_WHILE_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

static void
test_multiline_until(void)
{
	static const gchar * const src[] = {
		"until true; do",
		"    export BACON_ML_UNTIL=ran",
		"done",
		"export BACON_ML_UNTIL_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_null(bacon_environment_get(env, "BACON_ML_UNTIL"));
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_UNTIL_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

static void
test_multiline_case(void)
{
	static const gchar * const src[] = {
		"case start in",
		"    start) export BACON_ML_CASE=matched ;;",
		"    *) export BACON_ML_CASE=fell ;;",
		"esac",
		"export BACON_ML_CASE_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_CASE"),
	                ==, "matched");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_CASE_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

/* A nested compound must not close the outer one early. */
static void
test_multiline_nested(void)
{
	static const gchar * const src[] = {
		"for i in a b; do",
		"    if true; then",
		"        export BACON_ML_NESTED=$i",
		"    fi",
		"done",
		"export BACON_ML_NEST_AFTER=after",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_NESTED"),
	                ==, "b");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_NEST_AFTER"),
	                ==, "after");

	g_object_unref(shell);
}

/* Single-line compounds must keep working through the same path. */
static void
test_singleline_compound_still_works(void)
{
	static const gchar * const src[] = {
		"for i in one two; do export BACON_ML_ONELINE=$i; done",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ML_ONELINE"),
	                ==, "two");

	g_object_unref(shell);
}


/* ==== command-not-found reporting and errexit ==== */

/*
 * An unknown command used to print nothing and leave $? at 0, so the
 * failure was invisible and `set -e` could not see it either.
 */
static void
test_unknown_command_returns_127(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "zz-no-such-command-anywhere");
	g_assert_cmpint(ret, ==, 127);

	g_object_unref(shell);
}

/*
 * The errexit check used to sit above the pipeline_done label, so every
 * goto that finished a pipeline early -- including command-not-found --
 * escaped it.
 */
static void
test_errexit_catches_unknown_command(void)
{
	static const gchar * const src[] = {
		"set -e",
		"zz-no-such-command-anywhere",
		"export BACON_ERREXIT_AFTER=ran",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	/* set -e must stop before the following line runs. */
	g_assert_null(bacon_environment_get(env, "BACON_ERREXIT_AFTER"));

	g_object_unref(shell);
}

static void
test_errexit_still_catches_false(void)
{
	static const gchar * const src[] = {
		"set -e",
		"false",
		"export BACON_ERREXIT_FALSE_AFTER=ran",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_null(bacon_environment_get(env, "BACON_ERREXIT_FALSE_AFTER"));

	g_object_unref(shell);
}

/* Without -e an unknown command must not stop the script. */
static void
test_unknown_command_continues_without_errexit(void)
{
	static const gchar * const src[] = {
		"zz-no-such-command-anywhere",
		"export BACON_NOERREXIT_AFTER=ran",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_NOERREXIT_AFTER"),
	                ==, "ran");

	g_object_unref(shell);
}


/* ==== Parser fixes: assignments, case subjects, for lists ==== */

/*
 * strip_shell_value() used to consume to the end of the line, so
 * `FOO=bar; echo hi` parsed as one assignment whose value was
 * "bar; echo hi" -- the echo never ran and $FOO held the whole tail.
 */
static void
test_assignment_then_command(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"BACON_ASSIGN_A=bar; export BACON_ASSIGN_RAN=yes");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ASSIGN_A"),
	                ==, "bar");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_ASSIGN_RAN"),
	                ==, "yes");

	g_object_unref(shell);
}

/* A later command must see a variable assigned earlier on the line. */
static void
test_assignment_visible_to_following_command(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"BACON_ASSIGN_B=hello; export BACON_ASSIGN_SEEN=$BACON_ASSIGN_B");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_ASSIGN_SEEN"),
	                ==, "hello");

	g_object_unref(shell);
}

/* `FOO=bar cmd` runs cmd, and FOO does not outlive it. */
static void
test_assignment_prefix_runs_command_and_restores(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"BACON_PREFIX_V=temp export BACON_PREFIX_RAN=yes");

	/* The command ran ... */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_PREFIX_RAN"),
	                ==, "yes");
	/* ... and the prefix did not persist. */
	g_assert_null(bacon_environment_get(env, "BACON_PREFIX_V"));

	g_object_unref(shell);
}

/*
 * POSIX: a prefix assignment is exported to that command only.
 * bacon_environment_set() never touched the process environment, and
 * fork/execvp inherited the process env, so `FOO=bar printenv FOO`
 * printed nothing and `export FOO=old; FOO=new; printenv FOO` still
 * showed old.
 */
static gchar *
run_printenv(BaconShell *shell, const gchar *prefix, const gchar *var)
{
	gchar *printenv;
	gchar *tmp;
	gchar *cmd;
	gchar *contents;
	gint fd;

	printenv = g_find_program_in_path("printenv");
	g_assert_nonnull(printenv);

	fd = g_file_open_tmp("bacon-printenv-XXXXXX", &tmp, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	cmd = g_strdup_printf("%s%s %s > %s", prefix, printenv, var, tmp);
	(void)bacon_shell_execute_line(shell, cmd);
	g_free(cmd);
	g_free(printenv);

	contents = NULL;
	g_file_get_contents(tmp, &contents, NULL, NULL);
	g_unlink(tmp);
	g_free(tmp);
	g_assert_nonnull(contents);
	return g_strstrip(contents);
}

static void
test_assignment_prefix_visible_to_external(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gchar *out;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	out = run_printenv(shell, "BACON_EXT_PREFIX=secret ",
	                   "BACON_EXT_PREFIX");
	g_assert_cmpstr(out, ==, "secret");
	g_free(out);
	g_assert_null(bacon_environment_get(env, "BACON_EXT_PREFIX"));

	g_object_unref(shell);
}

static void
test_exported_assignment_visible_to_external(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();

	bacon_shell_execute_line(shell, "export BACON_EXT_EXPORTED=old");
	bacon_shell_execute_line(shell, "BACON_EXT_EXPORTED=new");
	out = run_printenv(shell, "", "BACON_EXT_EXPORTED");
	g_assert_cmpstr(out, ==, "new");
	g_free(out);

	g_object_unref(shell);
}

static void
test_command_prefix_visible_to_external(void)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gchar *out;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	out = run_printenv(shell, "BACON_CMD_PREFIX=secret command ",
	                   "BACON_CMD_PREFIX");
	g_assert_cmpstr(out, ==, "secret");
	g_free(out);
	g_assert_null(bacon_environment_get(env, "BACON_CMD_PREFIX"));

	g_object_unref(shell);
}

/* `command` must search the shell PATH, not the process PATH. */
static void
test_command_uses_shell_path(void)
{
	BaconShell *shell;
	gchar *tmp;
	gchar *probe;
	gint ret;

	tmp = g_dir_make_tmp("bacon-command-path-XXXXXX", NULL);
	g_assert_nonnull(tmp);
	probe = g_build_filename(tmp, "zzbaconcmdprobe", NULL);
	g_assert_true(g_file_set_contents(probe, "#!/bin/sh\nexit 0\n",
	                                  -1, NULL));
	g_assert_cmpint(g_chmod(probe, 0700), ==, 0);
	g_assert_null(g_find_program_in_path("zzbaconcmdprobe"));

	shell = make_shell();
	bacon_environment_set(bacon_shell_get_environment(shell),
	                      "PATH", tmp);
	ret = bacon_shell_execute_line(shell, "command zzbaconcmdprobe");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
	g_assert_cmpint(g_unlink(probe), ==, 0);
	g_assert_cmpint(g_rmdir(tmp), ==, 0);
	g_free(probe);
	g_free(tmp);
}

/*
 * exec replaces this process, so the test forks: the child runs
 * `FOO=bar exec printenv FOO` and the parent reads stdout.
 */
static gchar *
run_exec_printenv(BaconShell *shell, const gchar *prefix, const gchar *var)
{
	gchar *printenv;
	gchar *line;
	int pipefd[2];
	pid_t pid;
	GString *buf;
	gchar chunk[256];
	gssize n;
	int status;

	printenv = g_find_program_in_path("printenv");
	g_assert_nonnull(printenv);
	line = g_strdup_printf("%sexec %s %s", prefix, printenv, var);
	g_free(printenv);

	g_assert_cmpint(pipe(pipefd), ==, 0);
	pid = fork();
	g_assert_cmpint(pid, >=, 0);
	if (pid == 0) {
		close(pipefd[0]);
		dup2(pipefd[1], STDOUT_FILENO);
		close(pipefd[1]);
		bacon_shell_execute_line(shell, line);
		_exit(127);
	}

	close(pipefd[1]);
	g_free(line);
	buf = g_string_new(NULL);
	while ((n = read(pipefd[0], chunk, sizeof(chunk))) > 0)
		g_string_append_len(buf, chunk, n);
	close(pipefd[0]);
	g_assert_cmpint(waitpid(pid, &status, 0), ==, pid);

	return g_strstrip(g_string_free(buf, FALSE));
}

static void
test_exec_prefix_visible_to_external(void)
{
	BaconShell *shell;
	gchar *out;

	shell = make_shell();
	out = run_exec_printenv(shell, "BACON_EXEC_PREFIX=secret ",
	                        "BACON_EXEC_PREFIX");
	g_assert_cmpstr(out, ==, "secret");
	g_free(out);
	g_object_unref(shell);
}

/*
 * Compound commands are detected before variable expansion, so the case
 * subject arrived unexpanded: `case $V in` compared the literal "$V"
 * and matched nothing, not even *).
 */
static void
test_case_matches_variable_subject(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "BACON_CASE_V=hello");
	bacon_shell_execute_line(shell,
		"case $BACON_CASE_V in hello) export BACON_CASE_R=matched ;; "
		"*) export BACON_CASE_R=fell ;; esac");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE_R"),
	                ==, "matched");

	g_object_unref(shell);
}

static void
test_case_variable_subject_falls_through(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "BACON_CASE_W=zzz");
	bacon_shell_execute_line(shell,
		"case $BACON_CASE_W in hello) export BACON_CASE_S=matched ;; "
		"*) export BACON_CASE_S=fell ;; esac");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE_S"), ==, "fell");

	g_object_unref(shell);
}

/* A quoted subject must compare its value, not the quotes. */
static void
test_case_quoted_variable_subject(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "BACON_CASE_Q=abc");
	bacon_shell_execute_line(shell,
		"case \"$BACON_CASE_Q\" in a*) export BACON_CASE_T=glob ;; "
		"*) export BACON_CASE_T=no ;; esac");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_CASE_T"), ==, "glob");

	g_object_unref(shell);
}

/*
 * The for list was split raw, so `for f in $(cmd)` iterated the
 * fragments of the unexpanded text.
 */
static void
test_for_list_expands_command_substitution(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"for w in $(echo alpha beta); do export BACON_FOR_CS=$w; done");

	/* Last iteration wins; "beta" proves both words were real. */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_CS"), ==, "beta");

	g_object_unref(shell);
}

static void
test_for_list_expands_variable(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "BACON_FOR_L=\"x y\"");
	bacon_shell_execute_line(shell,
		"for w in $BACON_FOR_L; do export BACON_FOR_V=$w; done");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_V"), ==, "y");

	g_object_unref(shell);
}

/* An unmatched glob stays literal, as POSIX requires. */
static void
test_for_list_glob_no_match_is_literal(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"for w in *.bacon-no-such-suffix; do export BACON_FOR_G=$w; done");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_FOR_G"),
	                ==, "*.bacon-no-such-suffix");

	g_object_unref(shell);
}


/* ==== set --, set -u, and assignments in any position ==== */

/*
 * `set -- a b c` replaces the positional parameters.  It used to be
 * rejected outright as "set: --: invalid option", so there was no way
 * to populate $1..$N at all.
 */
static void
test_set_dashdash_sets_positional_params(void)
{
	static const gchar * const src[] = {
		"set -- alpha beta gamma",
		"export BACON_POS_1=$1",
		"export BACON_POS_3=$3",
		"export BACON_POS_N=$#",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_POS_1"), ==, "alpha");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_POS_3"), ==, "gamma");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_POS_N"), ==, "3");

	g_object_unref(shell);
}

/* A second `set --` must replace, not append to, the previous set. */
static void
test_set_dashdash_replaces_previous(void)
{
	static const gchar * const src[] = {
		"set -- a b c",
		"set -- x",
		"export BACON_POS2_N=$#",
		"export BACON_POS2_1=$1",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_POS2_N"), ==, "1");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_POS2_1"), ==, "x");

	g_object_unref(shell);
}

/*
 * An assignment that is not the first statement of the line used to
 * fall through to command lookup, because try_variable_assignment()
 * only inspects the head of the line.  It failed silently until
 * command-not-found reporting was added.
 */
static void
test_assignment_in_loop_body(void)
{
	static const gchar * const src[] = {
		"for i in one two; do",
		"    BACON_LOOPVAR=$i",
		"    export BACON_LOOP_SEEN=$BACON_LOOPVAR",
		"done",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_LOOPVAR"), ==, "two");

	g_object_unref(shell);
}

/* `set -- ...` must not be mistaken for C: the `--` scans as a
 * decrement operator to the C-detection heuristics. */
static void
test_builtin_line_is_not_c(void)
{
	static const gchar * const src[] = {
		"set -- a b",
		"export BACON_NOTC=$1",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_NOTC"), ==, "a");

	g_object_unref(shell);
}


/* ==== Per-statement expansion ====
 *
 * Expansion used to run once over the whole line before anything in it
 * executed, so a later statement could not see an earlier one's effect:
 * `true; X=1; echo $X` printed empty and `cd /tmp; pwd` reported the
 * old directory. A multi-statement line is now split at top-level
 * `;`/`&&`/`||` before expansion, and each statement expands at its own
 * execution time.
 */

static void
test_statement_sees_earlier_assignment(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	/* The assignment is not the first statement, so the head-of-line
	 * assignment path does not apply -- this is the general case. */
	bacon_shell_execute_line(shell,
		"true; BACON_SEQ_V=late; export BACON_SEQ_SEEN=$BACON_SEQ_V");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_SEQ_SEEN"),
	                ==, "late");

	g_object_unref(shell);
}

static void
test_and_or_short_circuit(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "true && export BACON_SC_AND=ran");
	bacon_shell_execute_line(shell, "false && export BACON_SC_AND_NOT=ran");
	bacon_shell_execute_line(shell, "false || export BACON_SC_OR=ran");
	bacon_shell_execute_line(shell, "true || export BACON_SC_OR_NOT=ran");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_SC_AND"), ==, "ran");
	g_assert_null(bacon_environment_get(env, "BACON_SC_AND_NOT"));
	g_assert_cmpstr(bacon_environment_get(env, "BACON_SC_OR"), ==, "ran");
	g_assert_null(bacon_environment_get(env, "BACON_SC_OR_NOT"));

	g_object_unref(shell);
}

/* A separator inside quotes is not a statement boundary. */
static void
test_quoted_separator_does_not_split(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell, "export BACON_QSEP=\"a;b\"");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_QSEP"), ==, "a;b");

	bacon_shell_execute_line(shell, "export BACON_QSEP2=\"x && y\"");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_QSEP2"), ==, "x && y");

	g_object_unref(shell);
}

/* Compound commands own their internal `;` and must not be split. */
static void
test_compound_on_one_line_not_split(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"for i in one two; do export BACON_SPLIT_LOOP=$i; done");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_SPLIT_LOOP"),
	                ==, "two");

	g_object_unref(shell);
}

/* `exit` must stop the rest of the statement list. */
static void
test_exit_stops_statement_list(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"export BACON_EXITSEQ_A=ran; exit 3; "
		"export BACON_EXITSEQ_B=ran");

	g_assert_cmpstr(bacon_environment_get(env, "BACON_EXITSEQ_A"),
	                ==, "ran");
	g_assert_null(bacon_environment_get(env, "BACON_EXITSEQ_B"));

	g_object_unref(shell);
}


/* ==== trap ... EXIT ==== */

/*
 * EXIT is signal 0, so there is no sigaction() to fire it: the shell has
 * to run it on the way out, and nothing did. The action was stored and
 * printed by `trap -p`, but never executed. bacon_shell_shutdown() now
 * runs it, and every execution mode calls that -- previously only the
 * interactive REPL did any shutdown work at all.
 */
static void
test_trap_exit_runs_on_shutdown(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	/* make_shell() registers only a handful of builtins; trap is
	 * not among them. */
	bacon_shell_register_default_builtins(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"trap \"export BACON_TRAP_RAN=yes\" EXIT");

	/* Not yet -- the trap fires at shutdown, not when it is set. */
	g_assert_null(bacon_environment_get(env, "BACON_TRAP_RAN"));

	bacon_shell_shutdown(shell);

	g_assert_cmpstr(bacon_environment_get(env, "BACON_TRAP_RAN"),
	                ==, "yes");

	g_object_unref(shell);
}

/* Shutting down twice must not run the trap twice. */
static void
test_trap_exit_runs_once(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	/* make_shell() registers only a handful of builtins; trap is
	 * not among them. */
	bacon_shell_register_default_builtins(shell);
	env = bacon_shell_get_environment(shell);

	bacon_shell_execute_line(shell,
		"trap \"export BACON_TRAP_ONCE=first\" EXIT");

	bacon_shell_shutdown(shell);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_TRAP_ONCE"),
	                ==, "first");

	/* A second shutdown is a no-op, and the trap is cleared anyway. */
	bacon_shell_execute_line(shell, "export BACON_TRAP_ONCE=second");
	bacon_shell_shutdown(shell);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_TRAP_ONCE"),
	                ==, "second");

	g_object_unref(shell);
}

/* No trap set: shutdown must still be harmless. */
static void
test_shutdown_without_trap(void)
{
	BaconShell *shell;

	shell = make_shell();
	/* make_shell() registers only a handful of builtins; trap is
	 * not among them. */
	bacon_shell_register_default_builtins(shell);
	bacon_shell_execute_line(shell, "true");
	bacon_shell_shutdown(shell);
	g_object_unref(shell);
}


/* A compound after another statement on the same line. */
static void
test_compound_after_statement(void)
{
	static const gchar * const src[] = {
		"export BACON_CAS_PRE=yes; for i in one two; do "
		"export BACON_CAS_LOOP=$i; done; export BACON_CAS_POST=yes",
		NULL
	};
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);

	run_lines(shell, src);

	/* The loop used to be torn into "for i in one two", "do ..." and
	 * "done" and dispatched as three separate commands. */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CAS_PRE"), ==, "yes");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CAS_LOOP"), ==, "two");
	g_assert_cmpstr(bacon_environment_get(env, "BACON_CAS_POST"), ==, "yes");

	g_object_unref(shell);
}

/*
 * C statements are separated by `;` too. Splitting them would send each
 * fragment to its own compilation, leaving a variable declared on one
 * line undeclared on the next, so C lines are never split.
 */
static void
test_c_line_not_split(void)
{
	static const gchar * const src[] = {
		"int bacon_c_split_x = 41;",
		"bacon_c_split_x = bacon_c_split_x + 1;",
		NULL
	};
	BaconShell *shell;

	shell = make_shell();

	/* Must not raise "command not found" for the fragments; a
	 * successful run is the assertion. */
	run_lines(shell, src);

	g_object_unref(shell);
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* If/elif/else/fi */
	g_test_add_func("/control/if/true-branch",
	                test_if_true_branch);
	g_test_add_func("/control/if/false-branch",
	                test_if_false_branch);
	g_test_add_func("/control/if/elif",
	                test_if_elif);
	g_test_add_func("/control/if/false-no-else",
	                test_if_false_no_else);

	/* For loop */
	g_test_add_func("/control/for/basic",
	                test_for_basic);
	g_test_add_func("/control/for/single-item",
	                test_for_single_item);
	g_test_add_func("/control/for/multiple-words",
	                test_for_multiple_words);
	g_test_add_func("/control/for/empty-list-semicolon",
	                test_for_empty_list_semicolon);
	g_test_add_func("/control/for/empty-list-no-space",
	                test_for_empty_list_no_space);
	g_test_add_func("/control/for/empty-list-multi-semicolon",
	                test_for_empty_list_multi_semicolon);
	g_test_add_func("/control/for/leading-semicolon",
	                test_for_leading_semicolon);
	g_test_add_func("/control/for/whitespace-only-list",
	                test_for_whitespace_only_list);
	g_test_add_func("/control/for/normal-still-works",
	                test_for_normal_still_works);
	g_test_add_func("/control/for/item-containing-semicolon-in-quotes",
	                test_for_item_containing_semicolon_in_quotes);

	/* While/until */
	g_test_add_func("/control/while/basic",
	                test_while_basic);
	g_test_add_func("/control/until/basic",
	                test_until_basic);

	/* Case */
	g_test_add_func("/control/case/basic",
	                test_case_basic);
	g_test_add_func("/control/case/default",
	                test_case_default);
	g_test_add_func("/control/case/glob-pattern",
	                test_case_glob_pattern);
	g_test_add_func("/control/case/pipe-pattern",
	                test_case_pipe_pattern);
	g_test_add_func("/control/case/no-match",
	                test_case_no_match);

	/* Shell functions */
	g_test_add_func("/control/function/define-and-call",
	                test_function_define_and_call);
	g_test_add_func("/control/function/with-args",
	                test_function_with_args);
	g_test_add_func("/control/function/overwrite",
	                test_function_overwrite);

	/* Variable assignment */
	g_test_add_func("/control/var/assignment",
	                test_var_assignment);
	g_test_add_func("/control/var/assignment-with-spaces",
	                test_var_assignment_with_spaces);

	/* Execute basics */
	g_test_add_func("/control/exec/simple-command",
	                test_execute_simple_command);
	g_test_add_func("/control/exec/empty-line",
	                test_execute_empty_line);
	g_test_add_func("/control/exec/comment",
	                test_execute_comment);
	g_test_add_func("/control/exec/semicolon-sequence",
	                test_execute_semicolon_sequence);
	g_test_add_func("/control/exec/last-exit-code",
	                test_execute_last_exit_code);

	/* Multi-line compounds via execute_lines() (script / piped stdin) */
	g_test_add_func("/control/multiline/for",
	                test_multiline_for);
	g_test_add_func("/control/multiline/if-true-branch",
	                test_multiline_if_true_branch);
	g_test_add_func("/control/multiline/if-else-branch",
	                test_multiline_if_else_branch);
	g_test_add_func("/control/multiline/while",
	                test_multiline_while);
	g_test_add_func("/control/multiline/until",
	                test_multiline_until);
	g_test_add_func("/control/multiline/case",
	                test_multiline_case);
	g_test_add_func("/control/multiline/nested",
	                test_multiline_nested);
	g_test_add_func("/control/multiline/single-line-still-works",
	                test_singleline_compound_still_works);

	/* command-not-found reporting and errexit */
	g_test_add_func("/control/notfound/returns-127",
	                test_unknown_command_returns_127);
	g_test_add_func("/control/errexit/catches-unknown-command",
	                test_errexit_catches_unknown_command);
	g_test_add_func("/control/errexit/still-catches-false",
	                test_errexit_still_catches_false);
	g_test_add_func("/control/notfound/continues-without-errexit",
	                test_unknown_command_continues_without_errexit);

	/* Parser fixes: assignments, case subjects, for lists */
	g_test_add_func("/control/assign/then-command",
	                test_assignment_then_command);
	g_test_add_func("/control/assign/visible-to-following-command",
	                test_assignment_visible_to_following_command);
	g_test_add_func("/control/assign/prefix-runs-and-restores",
	                test_assignment_prefix_runs_command_and_restores);
	g_test_add_func("/control/assign/prefix-visible-to-external",
	                test_assignment_prefix_visible_to_external);
	g_test_add_func("/control/assign/exported-visible-to-external",
	                test_exported_assignment_visible_to_external);
	g_test_add_func("/control/assign/command-prefix-visible-to-external",
	                test_command_prefix_visible_to_external);
	g_test_add_func("/control/assign/command-uses-shell-path",
	                test_command_uses_shell_path);
	g_test_add_func("/control/assign/exec-prefix-visible-to-external",
	                test_exec_prefix_visible_to_external);
	g_test_add_func("/control/case/variable-subject-matches",
	                test_case_matches_variable_subject);
	g_test_add_func("/control/case/variable-subject-falls-through",
	                test_case_variable_subject_falls_through);
	g_test_add_func("/control/case/quoted-variable-subject",
	                test_case_quoted_variable_subject);
	g_test_add_func("/control/for/list-expands-command-substitution",
	                test_for_list_expands_command_substitution);
	g_test_add_func("/control/for/list-expands-variable",
	                test_for_list_expands_variable);
	g_test_add_func("/control/for/glob-no-match-is-literal",
	                test_for_list_glob_no_match_is_literal);

	/* set --, and assignments in any position */
	g_test_add_func("/control/set/dashdash-positional-params",
	                test_set_dashdash_sets_positional_params);
	g_test_add_func("/control/set/dashdash-replaces-previous",
	                test_set_dashdash_replaces_previous);
	g_test_add_func("/control/assign/in-loop-body",
	                test_assignment_in_loop_body);
	g_test_add_func("/control/detect/builtin-line-is-not-c",
	                test_builtin_line_is_not_c);

	/* Per-statement expansion */
	g_test_add_func("/control/seq/sees-earlier-assignment",
	                test_statement_sees_earlier_assignment);
	g_test_add_func("/control/seq/and-or-short-circuit",
	                test_and_or_short_circuit);
	g_test_add_func("/control/seq/quoted-separator-not-split",
	                test_quoted_separator_does_not_split);
	g_test_add_func("/control/seq/compound-one-line-not-split",
	                test_compound_on_one_line_not_split);
	g_test_add_func("/control/seq/exit-stops-list",
	                test_exit_stops_statement_list);

	/* trap ... EXIT */
	g_test_add_func("/control/trap/exit-runs-on-shutdown",
	                test_trap_exit_runs_on_shutdown);
	g_test_add_func("/control/trap/exit-runs-once",
	                test_trap_exit_runs_once);
	g_test_add_func("/control/trap/shutdown-without-trap",
	                test_shutdown_without_trap);
	g_test_add_func("/control/seq/compound-after-statement",
	                test_compound_after_statement);
	g_test_add_func("/control/seq/c-line-not-split",
	                test_c_line_not_split);

	return g_test_run();
}

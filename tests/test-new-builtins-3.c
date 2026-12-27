/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-new-builtins-3.c - Tests for third batch of builtins:
 *   bg, fg, kill, disown, declare/typeset, readonly, local,
 *   return, break, continue, builtin, getopts
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>

#include "../src/bacon-types.h"
#include "../src/interfaces/bacon-executable.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-bg-command.h"
#include "../src/commands/bacon-fg-command.h"
#include "../src/commands/bacon-kill-command.h"
#include "../src/commands/bacon-disown-command.h"
#include "../src/commands/bacon-declare-command.h"
#include "../src/commands/bacon-readonly-command.h"
#include "../src/commands/bacon-local-command.h"
#include "../src/commands/bacon-return-command.h"
#include "../src/commands/bacon-break-command.h"
#include "../src/commands/bacon-continue-command.h"
#include "../src/commands/bacon-builtin-command.h"
#include "../src/commands/bacon-getopts-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-job-manager.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	return bacon_shell_new(0);
}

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

/* ==== bg Tests ==== */

static void
test_bg_no_shell(void)
{
	BaconBgCommand *bg;
	gint ret;

	bg = bacon_bg_command_new();
	g_assert_nonnull(bg);

	/* bg with no shell context should return error */
	ret = run_cmd(BACON_COMMAND(bg), NULL, "bg", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(bg);
}

static void
test_bg_no_jobs(void)
{
	BaconBgCommand *bg;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	bg = bacon_bg_command_new();

	/* bg with no stopped jobs should return error */
	ret = run_cmd(BACON_COMMAND(bg), shell, "bg", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(bg);
	g_object_unref(shell);
}

static void
test_bg_metadata(void)
{
	BaconBgCommand *bg;

	bg = bacon_bg_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(bg)), ==, "bg");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(bg)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(bg)));

	g_object_unref(bg);
}

/* ==== fg Tests ==== */

static void
test_fg_no_shell(void)
{
	BaconFgCommand *fg;
	gint ret;

	fg = bacon_fg_command_new();
	g_assert_nonnull(fg);

	/* fg with no shell context should return error */
	ret = run_cmd(BACON_COMMAND(fg), NULL, "fg", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(fg);
}

static void
test_fg_no_jobs(void)
{
	BaconFgCommand *fg;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	fg = bacon_fg_command_new();

	/* fg with no jobs should return error */
	ret = run_cmd(BACON_COMMAND(fg), shell, "fg", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(fg);
	g_object_unref(shell);
}

static void
test_fg_metadata(void)
{
	BaconFgCommand *fg;

	fg = bacon_fg_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(fg)), ==, "fg");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(fg)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(fg)));

	g_object_unref(fg);
}

/* ==== kill Tests ==== */

static void
test_kill_list_signals(void)
{
	BaconKillCommand *k;
	gint ret;

	k = bacon_kill_command_new();

	/* kill -l should list signals and return 0 */
	ret = run_cmd(BACON_COMMAND(k), NULL, "kill", "-l", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(k);
}

static void
test_kill_no_args(void)
{
	BaconKillCommand *k;
	gint ret;

	k = bacon_kill_command_new();

	/* kill with no args should return error */
	ret = run_cmd(BACON_COMMAND(k), NULL, "kill", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(k);
}

static void
test_kill_invalid_signal(void)
{
	BaconKillCommand *k;
	gint ret;

	k = bacon_kill_command_new();

	/* kill with invalid signal name should return error */
	ret = run_cmd(BACON_COMMAND(k), NULL,
	              "kill", "-NOSUCHSIG", "1", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(k);
}

static void
test_kill_nonexistent_pid(void)
{
	BaconKillCommand *k;
	gint ret;

	k = bacon_kill_command_new();

	/*
	 * Use a very high PID that (almost certainly) doesn't exist.
	 * kill() should fail with ESRCH.
	 */
	ret = run_cmd(BACON_COMMAND(k), NULL,
	              "kill", "999999999", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(k);
}

static void
test_kill_job_spec_no_jobs(void)
{
	BaconKillCommand *k;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	k = bacon_kill_command_new();

	/* kill %1 with no jobs should return error */
	ret = run_cmd(BACON_COMMAND(k), shell, "kill", "%1", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(k);
	g_object_unref(shell);
}

static void
test_kill_metadata(void)
{
	BaconKillCommand *k;

	k = bacon_kill_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(k)),
	                ==, "kill");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(k)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(k)));

	g_object_unref(k);
}

/* ==== disown Tests ==== */

static void
test_disown_no_shell(void)
{
	BaconDisownCommand *disown;
	gint ret;

	disown = bacon_disown_command_new();
	g_assert_nonnull(disown);

	/* disown with no shell context should return error */
	ret = run_cmd(BACON_COMMAND(disown), NULL, "disown", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(disown);
}

static void
test_disown_no_jobs(void)
{
	BaconDisownCommand *disown;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	disown = bacon_disown_command_new();

	/* disown with no jobs should return error */
	ret = run_cmd(BACON_COMMAND(disown), shell, "disown", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(disown);
	g_object_unref(shell);
}

static void
test_disown_invalid_job_spec(void)
{
	BaconDisownCommand *disown;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	disown = bacon_disown_command_new();

	/* disown with invalid job spec (no % prefix) should return error */
	ret = run_cmd(BACON_COMMAND(disown), shell,
	              "disown", "notajob", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(disown);
	g_object_unref(shell);
}

static void
test_disown_metadata(void)
{
	BaconDisownCommand *disown;

	disown = bacon_disown_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(disown)),
	                ==, "disown");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(disown)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(disown)));

	g_object_unref(disown);
}

/* ==== declare Tests ==== */

static void
test_declare_no_args(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	/* Set a variable so there's something to list */
	bacon_environment_set(env, "BACON_DECLARE_TEST", "hello");

	/* declare with no args should list all variables and return 0 */
	ret = run_cmd(BACON_COMMAND(decl), shell, "declare", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_set_variable(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "BACON_DECL_VAR=world", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_DECL_VAR"),
	                ==, "world");

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_nameref_basic(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	bacon_environment_set(env, "v", "hello");
	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-n", "r=v", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_true(bacon_environment_is_nameref(env, "r"));
	/* Reading the nameref resolves to the target's value. */
	g_assert_cmpstr(bacon_environment_get(env, "r"), ==, "hello");

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_nameref_writeback(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-n", "r=v", NULL);
	g_assert_cmpint(ret, ==, 0);
	/* Writing through the nameref mutates the target variable. */
	bacon_environment_set(env, "r", "world");
	g_assert_cmpstr(bacon_environment_get(env, "v"), ==, "world");
	g_assert_cmpstr(bacon_environment_get(env, "r"), ==, "world");

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_nameref_undefined_target(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-n", "r=missing", NULL);
	g_assert_cmpint(ret, ==, 0);
	/* An undefined target resolves to unset (NULL), no crash. */
	g_assert_null(bacon_environment_get(env, "r"));

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_nameref_chain(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	bacon_environment_set(env, "c", "x");
	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-n", "a=b", "-n", "b=c", NULL);
	g_assert_cmpint(ret, ==, 0);
	/* Chain a->b->c resolves fully to c's value. */
	g_assert_cmpstr(bacon_environment_get(env, "a"), ==, "x");

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_export(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-x", "BACON_EXPORTED_VAR=exported", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_EXPORTED_VAR"),
	                ==, "exported");
	g_assert_true(bacon_environment_is_exported(env, "BACON_EXPORTED_VAR"));

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_readonly(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-r", "BACON_DECL_RO=immutable", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_true(bacon_declare_is_readonly("BACON_DECL_RO"));

	/* Attempting to reassign a readonly var should fail */
	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "BACON_DECL_RO=changed", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_integer(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	decl = bacon_declare_command_new();

	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-i", "BACON_DECL_INT=42", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_true(bacon_environment_is_integer(bacon_shell_get_environment(shell), "BACON_DECL_INT"));

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_print_var(void)
{
	BaconDeclareCommand *decl;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	decl = bacon_declare_command_new();

	bacon_environment_set(env, "BACON_DECL_SHOW", "visible");

	/* declare -p VARNAME should show the specific variable */
	ret = run_cmd(BACON_COMMAND(decl), shell,
	              "declare", "-p", "BACON_DECL_SHOW", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(decl);
	g_object_unref(shell);
}

static void
test_declare_typeset_name(void)
{
	BaconDeclareCommand *decl;

	decl = bacon_declare_command_new();

	/*
	 * The declare command's canonical name is "declare".
	 * When registered as both "declare" and "typeset", the shell
	 * would resolve "typeset" to the same command object.
	 */
	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(decl)),
	                ==, "declare");

	g_object_unref(decl);
}

static void
test_declare_metadata(void)
{
	BaconDeclareCommand *decl;

	decl = bacon_declare_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(decl)),
	                ==, "declare");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(decl)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(decl)));
	g_assert_true(BACON_IS_EXECUTABLE(decl));

	g_object_unref(decl);
}

/* ==== readonly Tests ==== */

static void
test_readonly_print(void)
{
	BaconReadonlyCommand *ro;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ro = bacon_readonly_command_new();

	/* readonly -p should list readonly vars and return 0 */
	ret = run_cmd(BACON_COMMAND(ro), shell, "readonly", "-p", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(ro);
	g_object_unref(shell);
}

static void
test_readonly_set_with_value(void)
{
	BaconReadonlyCommand *ro;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	ro = bacon_readonly_command_new();

	ret = run_cmd(BACON_COMMAND(ro), shell,
	              "readonly", "BACON_RO_VAL=locked", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_RO_VAL"),
	                ==, "locked");
	g_assert_true(bacon_declare_is_readonly("BACON_RO_VAL"));

	g_object_unref(ro);
	g_object_unref(shell);
}

static void
test_readonly_mark_existing(void)
{
	BaconReadonlyCommand *ro;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	ro = bacon_readonly_command_new();

	/* Set the variable first */
	bacon_environment_set(env, "BACON_RO_EXIST", "original");

	/* Mark it readonly without providing a new value */
	ret = run_cmd(BACON_COMMAND(ro), shell,
	              "readonly", "BACON_RO_EXIST", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_true(bacon_declare_is_readonly("BACON_RO_EXIST"));

	/* The value should remain unchanged */
	g_assert_cmpstr(bacon_environment_get(env, "BACON_RO_EXIST"),
	                ==, "original");

	g_object_unref(ro);
	g_object_unref(shell);
}

static void
test_readonly_modify_fails(void)
{
	BaconReadonlyCommand *ro;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ro = bacon_readonly_command_new();

	/* Set and mark readonly */
	ret = run_cmd(BACON_COMMAND(ro), shell,
	              "readonly", "BACON_RO_NOCHG=fixed", NULL);
	g_assert_cmpint(ret, ==, 0);

	/* Attempt to change the value should fail */
	ret = run_cmd(BACON_COMMAND(ro), shell,
	              "readonly", "BACON_RO_NOCHG=different", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(ro);
	g_object_unref(shell);
}

static void
test_readonly_no_args(void)
{
	BaconReadonlyCommand *ro;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ro = bacon_readonly_command_new();

	/* readonly with no args is equivalent to readonly -p */
	ret = run_cmd(BACON_COMMAND(ro), shell, "readonly", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(ro);
	g_object_unref(shell);
}

static void
test_readonly_metadata(void)
{
	BaconReadonlyCommand *ro;

	ro = bacon_readonly_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(ro)),
	                ==, "readonly");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(ro)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(ro)));

	g_object_unref(ro);
}

/* ==== local Tests ==== */

static void
test_local_set_value(void)
{
	BaconLocalCommand *loc;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	loc = bacon_local_command_new();

	ret = run_cmd(BACON_COMMAND(loc), shell,
	              "local", "BACON_LOCAL_VAR=localval", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_LOCAL_VAR"),
	                ==, "localval");

	g_object_unref(loc);
	g_object_unref(shell);
}

static void
test_local_no_value(void)
{
	BaconLocalCommand *loc;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	loc = bacon_local_command_new();

	/* local name without = sets the variable to empty string */
	ret = run_cmd(BACON_COMMAND(loc), shell,
	              "local", "BACON_LOCAL_EMPTY", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_LOCAL_EMPTY"),
	                ==, "");

	g_object_unref(loc);
	g_object_unref(shell);
}

static void
test_local_no_args(void)
{
	BaconLocalCommand *loc;
	gint ret;

	loc = bacon_local_command_new();

	/* local with no args should return 0 */
	ret = run_cmd(BACON_COMMAND(loc), NULL, "local", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(loc);
}

static void
test_local_metadata(void)
{
	BaconLocalCommand *loc;

	loc = bacon_local_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(loc)),
	                ==, "local");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(loc)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(loc)));

	g_object_unref(loc);
}

/* ==== return Tests ==== */

static void
test_return_sets_flag(void)
{
	BaconReturnCommand *ret_cmd;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ret_cmd = bacon_return_command_new();

	bacon_return_clear();
	g_assert_false(bacon_return_is_requested());

	/* return with no explicit value uses shell's last exit code, which
	 * is 0 on a freshly made shell. */
	ret = run_cmd(BACON_COMMAND(ret_cmd), shell, "return", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_true(bacon_return_is_requested());

	bacon_return_clear();
	g_object_unref(ret_cmd);
	g_object_unref(shell);
}

static void
test_return_explicit_value(void)
{
	BaconReturnCommand *ret_cmd;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ret_cmd = bacon_return_command_new();

	bacon_return_clear();

	ret = run_cmd(BACON_COMMAND(ret_cmd), shell, "return", "42", NULL);
	g_assert_cmpint(ret, ==, 42);
	g_assert_true(bacon_return_is_requested());
	g_assert_cmpint(bacon_return_get_value(), ==, 42);

	bacon_return_clear();
	g_object_unref(ret_cmd);
	g_object_unref(shell);
}

static void
test_return_default_value(void)
{
	BaconReturnCommand *ret_cmd;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	ret_cmd = bacon_return_command_new();

	/* Set the shell's last exit code to 7 */
	bacon_shell_set_last_exit_code(shell, 7);
	bacon_return_clear();

	ret = run_cmd(BACON_COMMAND(ret_cmd), shell, "return", NULL);
	g_assert_cmpint(ret, ==, 7);
	g_assert_true(bacon_return_is_requested());
	g_assert_cmpint(bacon_return_get_value(), ==, 7);

	bacon_return_clear();
	g_object_unref(ret_cmd);
	g_object_unref(shell);
}

static void
test_return_clear_resets(void)
{
	BaconReturnCommand *ret_cmd;
	BaconShell *shell;

	shell = make_shell();
	ret_cmd = bacon_return_command_new();

	bacon_return_clear();
	run_cmd(BACON_COMMAND(ret_cmd), shell, "return", "99", NULL);
	g_assert_true(bacon_return_is_requested());
	g_assert_cmpint(bacon_return_get_value(), ==, 99);

	/* Clear should reset both flag and value */
	bacon_return_clear();
	g_assert_false(bacon_return_is_requested());
	g_assert_cmpint(bacon_return_get_value(), ==, 0);

	g_object_unref(ret_cmd);
	g_object_unref(shell);
}

static void
test_return_metadata(void)
{
	BaconReturnCommand *ret_cmd;

	ret_cmd = bacon_return_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(ret_cmd)),
	                ==, "return");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(ret_cmd)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(ret_cmd)));

	g_object_unref(ret_cmd);
}

/* ==== break Tests ==== */

static void
test_break_default_level(void)
{
	BaconBreakCommand *brk;
	gint ret;

	brk = bacon_break_command_new();

	bacon_break_clear();
	g_assert_cmpint(bacon_break_get_level(), ==, 0);

	/* break with no args sets level to 1 */
	ret = run_cmd(BACON_COMMAND(brk), NULL, "break", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpint(bacon_break_get_level(), ==, 1);

	bacon_break_clear();
	g_object_unref(brk);
}

static void
test_break_explicit_level(void)
{
	BaconBreakCommand *brk;
	gint ret;

	brk = bacon_break_command_new();

	bacon_break_clear();

	/* break 3 sets level to 3 */
	ret = run_cmd(BACON_COMMAND(brk), NULL, "break", "3", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpint(bacon_break_get_level(), ==, 3);

	bacon_break_clear();
	g_object_unref(brk);
}

static void
test_break_zero_invalid(void)
{
	BaconBreakCommand *brk;
	gint ret;

	brk = bacon_break_command_new();

	bacon_break_clear();

	/* break 0 is invalid (loop count must be > 0) */
	ret = run_cmd(BACON_COMMAND(brk), NULL, "break", "0", NULL);
	g_assert_cmpint(ret, ==, 1);
	g_assert_cmpint(bacon_break_get_level(), ==, 0);

	bacon_break_clear();
	g_object_unref(brk);
}

static void
test_break_decrement(void)
{
	BaconBreakCommand *brk;

	brk = bacon_break_command_new();

	bacon_break_clear();

	/* Set break level to 3 */
	run_cmd(BACON_COMMAND(brk), NULL, "break", "3", NULL);
	g_assert_cmpint(bacon_break_get_level(), ==, 3);

	/* Decrement should reduce by 1 */
	bacon_break_decrement();
	g_assert_cmpint(bacon_break_get_level(), ==, 2);

	bacon_break_decrement();
	g_assert_cmpint(bacon_break_get_level(), ==, 1);

	bacon_break_decrement();
	g_assert_cmpint(bacon_break_get_level(), ==, 0);

	/* Decrementing at 0 should stay at 0 */
	bacon_break_decrement();
	g_assert_cmpint(bacon_break_get_level(), ==, 0);

	bacon_break_clear();
	g_object_unref(brk);
}

static void
test_break_metadata(void)
{
	BaconBreakCommand *brk;

	brk = bacon_break_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(brk)),
	                ==, "break");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(brk)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(brk)));

	g_object_unref(brk);
}

/* ==== continue Tests ==== */

static void
test_continue_default_level(void)
{
	BaconContinueCommand *cont;
	gint ret;

	cont = bacon_continue_command_new();

	bacon_continue_clear();
	g_assert_cmpint(bacon_continue_get_level(), ==, 0);

	/* continue with no args sets level to 1 */
	ret = run_cmd(BACON_COMMAND(cont), NULL, "continue", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpint(bacon_continue_get_level(), ==, 1);

	bacon_continue_clear();
	g_object_unref(cont);
}

static void
test_continue_explicit_level(void)
{
	BaconContinueCommand *cont;
	gint ret;

	cont = bacon_continue_command_new();

	bacon_continue_clear();

	/* continue 5 sets level to 5 */
	ret = run_cmd(BACON_COMMAND(cont), NULL, "continue", "5", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpint(bacon_continue_get_level(), ==, 5);

	bacon_continue_clear();
	g_object_unref(cont);
}

static void
test_continue_zero_invalid(void)
{
	BaconContinueCommand *cont;
	gint ret;

	cont = bacon_continue_command_new();

	bacon_continue_clear();

	/* continue 0 is invalid (loop count must be > 0) */
	ret = run_cmd(BACON_COMMAND(cont), NULL, "continue", "0", NULL);
	g_assert_cmpint(ret, ==, 1);
	g_assert_cmpint(bacon_continue_get_level(), ==, 0);

	bacon_continue_clear();
	g_object_unref(cont);
}

static void
test_continue_decrement(void)
{
	BaconContinueCommand *cont;

	cont = bacon_continue_command_new();

	bacon_continue_clear();

	/* Set continue level to 2 */
	run_cmd(BACON_COMMAND(cont), NULL, "continue", "2", NULL);
	g_assert_cmpint(bacon_continue_get_level(), ==, 2);

	/* Decrement should reduce by 1 */
	bacon_continue_decrement();
	g_assert_cmpint(bacon_continue_get_level(), ==, 1);

	bacon_continue_decrement();
	g_assert_cmpint(bacon_continue_get_level(), ==, 0);

	/* Decrementing at 0 should stay at 0 */
	bacon_continue_decrement();
	g_assert_cmpint(bacon_continue_get_level(), ==, 0);

	bacon_continue_clear();
	g_object_unref(cont);
}

static void
test_continue_metadata(void)
{
	BaconContinueCommand *cont;

	cont = bacon_continue_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(cont)),
	                ==, "continue");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(cont)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(cont)));

	g_object_unref(cont);
}

/* ==== builtin Tests ==== */

static void
test_builtin_no_args(void)
{
	BaconBuiltinCommand *bi;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	bi = bacon_builtin_command_new();

	/* builtin with no args should return error */
	ret = run_cmd(BACON_COMMAND(bi), shell, "builtin", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(bi);
	g_object_unref(shell);
}

static void
test_builtin_true(void)
{
	BaconBuiltinCommand *bi;
	BaconTrueCommand *t;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	bi = bacon_builtin_command_new();

	/* Register "true" as a builtin */
	t = bacon_true_command_new();
	bacon_shell_register_builtin(shell, "true", BACON_COMMAND(t));
	g_object_unref(t);

	/* "builtin true" should run the true builtin and return 0 */
	ret = run_cmd(BACON_COMMAND(bi), shell, "builtin", "true", NULL);
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(bi);
	g_object_unref(shell);
}

static void
test_builtin_false(void)
{
	BaconBuiltinCommand *bi;
	BaconFalseCommand *f;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	bi = bacon_builtin_command_new();

	/* Register "false" as a builtin */
	f = bacon_false_command_new();
	bacon_shell_register_builtin(shell, "false", BACON_COMMAND(f));
	g_object_unref(f);

	/* "builtin false" should run the false builtin and return 1 */
	ret = run_cmd(BACON_COMMAND(bi), shell, "builtin", "false", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(bi);
	g_object_unref(shell);
}

static void
test_builtin_nonexistent(void)
{
	BaconBuiltinCommand *bi;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	bi = bacon_builtin_command_new();

	/* "builtin nosuchcmd" should return error */
	ret = run_cmd(BACON_COMMAND(bi), shell,
	              "builtin", "nosuchcmd_xyz_12345", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(bi);
	g_object_unref(shell);
}

static void
test_builtin_metadata(void)
{
	BaconBuiltinCommand *bi;

	bi = bacon_builtin_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(bi)),
	                ==, "builtin");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(bi)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(bi)));

	g_object_unref(bi);
}

/* ==== getopts Tests ==== */

static void
test_getopts_basic_option(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	go = bacon_getopts_command_new();

	/* Reset OPTIND for a fresh parse */
	bacon_environment_set(env, "OPTIND", "1");

	/*
	 * getopts optstring name [args]
	 * Parse -a from explicit args.
	 */
	ret = run_cmd(BACON_COMMAND(go), shell,
	              "getopts", "ab:", "OPT", "-a", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "OPT"), ==, "a");

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_option_with_arg(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	go = bacon_getopts_command_new();

	bacon_environment_set(env, "OPTIND", "1");

	/* Parse -b with its required argument "value" */
	ret = run_cmd(BACON_COMMAND(go), shell,
	              "getopts", "ab:", "OPT", "-b", "value", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "OPT"), ==, "b");
	g_assert_cmpstr(bacon_environment_get(env, "OPTARG"), ==, "value");

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_unknown_option(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	go = bacon_getopts_command_new();

	bacon_environment_set(env, "OPTIND", "1");

	/* -z is not in optstring "ab:" -- should set "?" */
	ret = run_cmd(BACON_COMMAND(go), shell,
	              "getopts", "ab:", "OPT", "-z", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "OPT"), ==, "?");

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_missing_argument(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	go = bacon_getopts_command_new();

	bacon_environment_set(env, "OPTIND", "1");

	/*
	 * -b requires an argument, but none is provided.
	 * In non-silent mode, OPT should be set to "?".
	 */
	ret = run_cmd(BACON_COMMAND(go), shell,
	              "getopts", "ab:", "OPT", "-b", NULL);
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "OPT"), ==, "?");

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_end_of_options(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	BaconEnvironment *env;
	gint ret;

	shell = make_shell();
	env = bacon_shell_get_environment(shell);
	go = bacon_getopts_command_new();

	bacon_environment_set(env, "OPTIND", "1");

	/*
	 * When no more options remain, getopts returns 1.
	 * Pass a non-option argument "foo".
	 */
	ret = run_cmd(BACON_COMMAND(go), shell,
	              "getopts", "ab:", "OPT", "foo", NULL);
	g_assert_cmpint(ret, ==, 1);
	g_assert_cmpstr(bacon_environment_get(env, "OPT"), ==, "?");

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_no_args(void)
{
	BaconGetoptsCommand *go;
	BaconShell *shell;
	gint ret;

	shell = make_shell();
	go = bacon_getopts_command_new();

	/* getopts with no arguments (need at least optstring + name) */
	ret = run_cmd(BACON_COMMAND(go), shell, "getopts", NULL);
	g_assert_cmpint(ret, ==, 1);

	g_object_unref(go);
	g_object_unref(shell);
}

static void
test_getopts_metadata(void)
{
	BaconGetoptsCommand *go;

	go = bacon_getopts_command_new();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(go)),
	                ==, "getopts");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(go)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(go)));

	g_object_unref(go);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* bg */
	g_test_add_func("/builtins3/bg/no-shell",     test_bg_no_shell);
	g_test_add_func("/builtins3/bg/no-jobs",       test_bg_no_jobs);
	g_test_add_func("/builtins3/bg/metadata",      test_bg_metadata);

	/* fg */
	g_test_add_func("/builtins3/fg/no-shell",      test_fg_no_shell);
	g_test_add_func("/builtins3/fg/no-jobs",        test_fg_no_jobs);
	g_test_add_func("/builtins3/fg/metadata",       test_fg_metadata);

	/* kill */
	g_test_add_func("/builtins3/kill/list-signals",    test_kill_list_signals);
	g_test_add_func("/builtins3/kill/no-args",         test_kill_no_args);
	g_test_add_func("/builtins3/kill/invalid-signal",  test_kill_invalid_signal);
	g_test_add_func("/builtins3/kill/nonexistent-pid", test_kill_nonexistent_pid);
	g_test_add_func("/builtins3/kill/job-spec-no-jobs", test_kill_job_spec_no_jobs);
	g_test_add_func("/builtins3/kill/metadata",        test_kill_metadata);

	/* disown */
	g_test_add_func("/builtins3/disown/no-shell",        test_disown_no_shell);
	g_test_add_func("/builtins3/disown/no-jobs",          test_disown_no_jobs);
	g_test_add_func("/builtins3/disown/invalid-job-spec", test_disown_invalid_job_spec);
	g_test_add_func("/builtins3/disown/metadata",         test_disown_metadata);

	/* declare */
	g_test_add_func("/builtins3/declare/no-args",      test_declare_no_args);
	g_test_add_func("/builtins3/declare/set-variable",  test_declare_set_variable);
	g_test_add_func("/builtins3/declare/export",        test_declare_export);
	g_test_add_func("/builtins3/declare/readonly",      test_declare_readonly);
	g_test_add_func("/builtins3/declare/integer",       test_declare_integer);
	g_test_add_func("/builtins3/declare/print-var",     test_declare_print_var);
	g_test_add_func("/builtins3/declare/typeset-name",  test_declare_typeset_name);
	g_test_add_func("/builtins3/declare/metadata",      test_declare_metadata);
	g_test_add_func("/builtins3/declare/nameref-basic",          test_declare_nameref_basic);
	g_test_add_func("/builtins3/declare/nameref-writeback",      test_declare_nameref_writeback);
	g_test_add_func("/builtins3/declare/nameref-undefined-target", test_declare_nameref_undefined_target);
	g_test_add_func("/builtins3/declare/nameref-chain",          test_declare_nameref_chain);

	/* readonly */
	g_test_add_func("/builtins3/readonly/print",          test_readonly_print);
	g_test_add_func("/builtins3/readonly/set-with-value",  test_readonly_set_with_value);
	g_test_add_func("/builtins3/readonly/mark-existing",   test_readonly_mark_existing);
	g_test_add_func("/builtins3/readonly/modify-fails",    test_readonly_modify_fails);
	g_test_add_func("/builtins3/readonly/no-args",         test_readonly_no_args);
	g_test_add_func("/builtins3/readonly/metadata",        test_readonly_metadata);

	/* local */
	g_test_add_func("/builtins3/local/set-value",    test_local_set_value);
	g_test_add_func("/builtins3/local/no-value",      test_local_no_value);
	g_test_add_func("/builtins3/local/no-args",       test_local_no_args);
	g_test_add_func("/builtins3/local/metadata",      test_local_metadata);

	/* return */
	g_test_add_func("/builtins3/return/sets-flag",       test_return_sets_flag);
	g_test_add_func("/builtins3/return/explicit-value",  test_return_explicit_value);
	g_test_add_func("/builtins3/return/default-value",   test_return_default_value);
	g_test_add_func("/builtins3/return/clear-resets",    test_return_clear_resets);
	g_test_add_func("/builtins3/return/metadata",        test_return_metadata);

	/* break */
	g_test_add_func("/builtins3/break/default-level",    test_break_default_level);
	g_test_add_func("/builtins3/break/explicit-level",   test_break_explicit_level);
	g_test_add_func("/builtins3/break/zero-invalid",     test_break_zero_invalid);
	g_test_add_func("/builtins3/break/decrement",        test_break_decrement);
	g_test_add_func("/builtins3/break/metadata",         test_break_metadata);

	/* continue */
	g_test_add_func("/builtins3/continue/default-level",   test_continue_default_level);
	g_test_add_func("/builtins3/continue/explicit-level",  test_continue_explicit_level);
	g_test_add_func("/builtins3/continue/zero-invalid",    test_continue_zero_invalid);
	g_test_add_func("/builtins3/continue/decrement",       test_continue_decrement);
	g_test_add_func("/builtins3/continue/metadata",        test_continue_metadata);

	/* builtin */
	g_test_add_func("/builtins3/builtin/no-args",       test_builtin_no_args);
	g_test_add_func("/builtins3/builtin/true",          test_builtin_true);
	g_test_add_func("/builtins3/builtin/false",         test_builtin_false);
	g_test_add_func("/builtins3/builtin/nonexistent",   test_builtin_nonexistent);
	g_test_add_func("/builtins3/builtin/metadata",      test_builtin_metadata);

	/* getopts */
	g_test_add_func("/builtins3/getopts/basic-option",      test_getopts_basic_option);
	g_test_add_func("/builtins3/getopts/option-with-arg",   test_getopts_option_with_arg);
	g_test_add_func("/builtins3/getopts/unknown-option",    test_getopts_unknown_option);
	g_test_add_func("/builtins3/getopts/missing-argument",  test_getopts_missing_argument);
	g_test_add_func("/builtins3/getopts/end-of-options",    test_getopts_end_of_options);
	g_test_add_func("/builtins3/getopts/no-args",           test_getopts_no_args);
	g_test_add_func("/builtins3/getopts/metadata",          test_getopts_metadata);

	return g_test_run();
}

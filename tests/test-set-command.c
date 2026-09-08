/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-set-command.c - Tests for the set builtin (flags and vi/emacs mode) */

#define BACON_COMPILATION

#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <readline/readline.h>

#include "../src/bacon-types.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-set-command.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"

/* ---- Helpers ---- */

static BaconSetCommand *
make_set(void)
{
	return bacon_set_command_new();
}

static gint
run_set(BaconSetCommand *set, gint argc, ...)
{
	gchar *argv[16];
	va_list ap;
	gint i;
	GError *error = NULL;
	gint ret;

	va_start(ap, argc);
	for (i = 0; i < argc && i < 15; i++)
		argv[i] = va_arg(ap, gchar *);
	va_end(ap);
	argv[i] = NULL;

	ret = bacon_command_run(BACON_COMMAND(set), argc, argv, NULL, &error);
	g_clear_error(&error);
	return ret;
}

/* ==== Short option flags ==== */

static void
test_set_errexit(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* Enable -e */
	g_assert_cmpint(run_set(set, 2, "set", "-e"), ==, 0);
	/* Disable +e */
	g_assert_cmpint(run_set(set, 2, "set", "+e"), ==, 0);

	g_object_unref(set);
}

static void
test_set_xtrace(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* Enable -x */
	g_assert_cmpint(run_set(set, 2, "set", "-x"), ==, 0);
	/* Disable +x */
	g_assert_cmpint(run_set(set, 2, "set", "+x"), ==, 0);

	g_object_unref(set);
}

static void
test_set_nounset(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 2, "set", "-u"), ==, 0);
	g_assert_cmpint(run_set(set, 2, "set", "+u"), ==, 0);

	g_object_unref(set);
}

static void
test_set_verbose(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 2, "set", "-v"), ==, 0);
	g_assert_cmpint(run_set(set, 2, "set", "+v"), ==, 0);

	g_object_unref(set);
}

static void
test_set_noexec(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 2, "set", "-n"), ==, 0);
	g_assert_cmpint(run_set(set, 2, "set", "+n"), ==, 0);

	g_object_unref(set);
}

static void
test_set_combined_short(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* Combined flags: -eux */
	g_assert_cmpint(run_set(set, 2, "set", "-eux"), ==, 0);
	/* Disable them */
	g_assert_cmpint(run_set(set, 2, "set", "+eux"), ==, 0);

	g_object_unref(set);
}

static void
test_set_invalid_short(void)
{
	BaconSetCommand *set;
	gint ret;

	set = make_set();

	/* Invalid short option should return 2 */
	ret = run_set(set, 2, "set", "-z");
	g_assert_cmpint(ret, ==, 2);

	g_object_unref(set);
}

/* ==== -o long options ==== */

static void
test_set_o_pipefail(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "pipefail"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "pipefail"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_errexit(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "errexit"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "errexit"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_nounset(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "nounset"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "nounset"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_noexec(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "noexec"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "noexec"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_verbose(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "verbose"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "verbose"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_xtrace(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpint(run_set(set, 3, "set", "-o", "xtrace"), ==, 0);
	g_assert_cmpint(run_set(set, 3, "set", "+o", "xtrace"), ==, 0);

	g_object_unref(set);
}

static void
test_set_o_invalid(void)
{
	BaconSetCommand *set;
	gint ret;

	set = make_set();

	ret = run_set(set, 3, "set", "-o", "bogus_option");
	g_assert_cmpint(ret, ==, 2);

	g_object_unref(set);
}

/* ==== vi/emacs mode ==== */

static void
test_set_o_vi(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* set -o vi should switch to vi mode */
	g_assert_cmpint(run_set(set, 3, "set", "-o", "vi"), ==, 0);
	g_assert_cmpint(rl_editing_mode, ==, 0);

	/* Restore to emacs mode */
	run_set(set, 3, "set", "-o", "emacs");

	g_object_unref(set);
}

static void
test_set_o_emacs(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* Ensure we start in emacs (or switch to vi first) */
	run_set(set, 3, "set", "-o", "vi");
	g_assert_cmpint(rl_editing_mode, ==, 0);

	/* set -o emacs should switch to emacs mode */
	g_assert_cmpint(run_set(set, 3, "set", "-o", "emacs"), ==, 0);
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_object_unref(set);
}

static void
test_set_plus_o_vi(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* set +o vi should switch to emacs (disabling vi) */
	run_set(set, 3, "set", "-o", "vi");
	g_assert_cmpint(rl_editing_mode, ==, 0);

	g_assert_cmpint(run_set(set, 3, "set", "+o", "vi"), ==, 0);
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_object_unref(set);
}

static void
test_set_plus_o_emacs(void)
{
	BaconSetCommand *set;

	set = make_set();

	/* set +o emacs should switch to vi (disabling emacs) */
	run_set(set, 3, "set", "-o", "emacs");
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_assert_cmpint(run_set(set, 3, "set", "+o", "emacs"), ==, 0);
	g_assert_cmpint(rl_editing_mode, ==, 0);

	/* Restore to emacs */
	run_set(set, 3, "set", "-o", "emacs");

	g_object_unref(set);
}

static BaconShell *
make_shell_with_set(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(BACON_FLAG_NONE);
	bacon_shell_register_default_builtins(shell);
	return shell;
}

static void
test_set_o_vi_persists_on_shell(void)
{
	BaconShell *shell;
	BaconFlags flags;

	shell = make_shell_with_set();

	g_assert_cmpint(bacon_shell_execute_line(shell, "set -o vi"), ==, 0);
	flags = bacon_shell_get_flags(shell);
	g_assert_true((flags & BACON_FLAG_VI) != 0);
	g_assert_true((flags & BACON_FLAG_EMACS) == 0);
	g_assert_cmpint(rl_editing_mode, ==, 0);

	g_object_unref(shell);
}

static void
test_set_o_emacs_clears_vi_flag(void)
{
	BaconShell *shell;
	BaconFlags flags;

	shell = make_shell_with_set();

	bacon_shell_execute_line(shell, "set -o vi");
	g_assert_cmpint(bacon_shell_execute_line(shell, "set -o emacs"), ==, 0);

	flags = bacon_shell_get_flags(shell);
	g_assert_true((flags & BACON_FLAG_EMACS) != 0);
	g_assert_true((flags & BACON_FLAG_VI) == 0);
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_object_unref(shell);
}

static void
test_apply_survives_rl_initialize(void)
{
	BaconShell *shell;

	shell = make_shell_with_set();
	g_setenv("INPUTRC", "/dev/null", TRUE);

	bacon_shell_execute_line(shell, "set -o vi");
	g_assert_cmpint(rl_editing_mode, ==, 0);

	/* REPL startup re-runs rl_initialize(), which resets to emacs. */
	rl_initialize();
	bacon_shell_apply_readline_editing_mode(shell);
	g_assert_cmpint(rl_editing_mode, ==, 0);

	bacon_shell_execute_line(shell, "set -o emacs");
	rl_initialize();
	bacon_shell_apply_readline_editing_mode(shell);
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_object_unref(shell);
}

static void
test_explicit_emacs_beats_editor(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell_with_set();
	env = bacon_shell_get_environment(shell);
	g_setenv("INPUTRC", "/dev/null", TRUE);

	bacon_environment_set(env, "VISUAL", "vim");
	bacon_environment_set(env, "EDITOR", "nvim");
	bacon_shell_execute_line(shell, "set -o emacs");

	rl_initialize();
	bacon_shell_apply_readline_editing_mode(shell);
	g_assert_cmpint(rl_editing_mode, ==, 1);

	g_object_unref(shell);
}

static void
test_editor_fallback_vi(void)
{
	BaconShell *shell;
	BaconEnvironment *env;

	shell = make_shell_with_set();
	env = bacon_shell_get_environment(shell);
	g_setenv("INPUTRC", "/dev/null", TRUE);

	bacon_environment_set(env, "EDITOR", "nvim");
	bacon_environment_unset(env, "VISUAL");

	rl_initialize();
	bacon_shell_apply_readline_editing_mode(shell);
	g_assert_cmpint(rl_editing_mode, ==, 0);

	g_object_unref(shell);
}

/* ==== No args (list options) ==== */

static void
test_set_no_args(void)
{
	BaconSetCommand *set;
	gint ret;

	set = make_set();

	/* set with no args should list options and return 0 */
	ret = run_set(set, 1, "set");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(set);
}

static void
test_set_dash_o_no_arg(void)
{
	BaconSetCommand *set;
	gint ret;

	set = make_set();

	/* set -o with no option name should list options */
	ret = run_set(set, 2, "set", "-o");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(set);
}

/* ==== Command metadata ==== */

static void
test_set_metadata(void)
{
	BaconSetCommand *set;

	set = make_set();

	g_assert_cmpstr(bacon_command_get_name(BACON_COMMAND(set)),
	                ==, "set");
	g_assert_nonnull(bacon_command_get_usage(BACON_COMMAND(set)));
	g_assert_nonnull(bacon_command_get_help(BACON_COMMAND(set)));

	g_object_unref(set);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Short options */
	g_test_add_func("/set/short/errexit",    test_set_errexit);
	g_test_add_func("/set/short/xtrace",     test_set_xtrace);
	g_test_add_func("/set/short/nounset",    test_set_nounset);
	g_test_add_func("/set/short/verbose",    test_set_verbose);
	g_test_add_func("/set/short/noexec",     test_set_noexec);
	g_test_add_func("/set/short/combined",   test_set_combined_short);
	g_test_add_func("/set/short/invalid",    test_set_invalid_short);

	/* -o long options */
	g_test_add_func("/set/long/pipefail",    test_set_o_pipefail);
	g_test_add_func("/set/long/errexit",     test_set_o_errexit);
	g_test_add_func("/set/long/nounset",     test_set_o_nounset);
	g_test_add_func("/set/long/noexec",      test_set_o_noexec);
	g_test_add_func("/set/long/verbose",     test_set_o_verbose);
	g_test_add_func("/set/long/xtrace",      test_set_o_xtrace);
	g_test_add_func("/set/long/invalid",     test_set_o_invalid);

	/* vi/emacs mode */
	g_test_add_func("/set/mode/vi",          test_set_o_vi);
	g_test_add_func("/set/mode/emacs",       test_set_o_emacs);
	g_test_add_func("/set/mode/plus-o-vi",   test_set_plus_o_vi);
	g_test_add_func("/set/mode/plus-o-emacs", test_set_plus_o_emacs);
	g_test_add_func("/set/mode/vi-persists-on-shell",
	                test_set_o_vi_persists_on_shell);
	g_test_add_func("/set/mode/emacs-clears-vi",
	                test_set_o_emacs_clears_vi_flag);
	g_test_add_func("/set/mode/survives-rl-initialize",
	                test_apply_survives_rl_initialize);
	g_test_add_func("/set/mode/explicit-emacs-beats-editor",
	                test_explicit_emacs_beats_editor);
	g_test_add_func("/set/mode/editor-fallback-vi",
	                test_editor_fallback_vi);

	/* Listing */
	g_test_add_func("/set/no-args",          test_set_no_args);
	g_test_add_func("/set/dash-o-no-arg",    test_set_dash_o_no_arg);

	/* Metadata */
	g_test_add_func("/set/metadata",         test_set_metadata);

	return g_test_run();
}

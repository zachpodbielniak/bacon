/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-eval-command.c - eval builtin: re-parse and execute arguments
 *
 * Usage: eval [arg ...]
 *
 * Concatenates all arguments with spaces, then re-parses and
 * executes the result as a shell command.
 */

#define BACON_COMPILATION
#include "bacon-eval-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconEvalCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconEvalCommand, bacon_eval_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_eval_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "eval";
}

static const gchar *
bacon_eval_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "eval [arg ...]";
}

static const gchar *
bacon_eval_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Concatenate arguments, re-parse, and execute as a command.";
}

static gint
bacon_eval_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	gchar *combined;
	gint result;

	(void)cmd;

	if (argc < 2)
		return 0;

	/* Join all arguments with spaces */
	combined = g_strjoinv(" ", argv + 1);

	/* Execute via the shell's execute method */
	(void)error;
	result = bacon_shell_run_script(BACON_SHELL(shell), combined);

	g_free(combined);
	return result;
}

static void
bacon_eval_command_class_init(BaconEvalCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_eval_command_run;
	cmd_class->get_name  = bacon_eval_command_get_name;
	cmd_class->get_usage = bacon_eval_command_get_usage;
	cmd_class->get_help  = bacon_eval_command_get_help;
}

static void
bacon_eval_command_init(BaconEvalCommand *self)
{
	(void)self;
}

BaconEvalCommand *
bacon_eval_command_new(void)
{
	return g_object_new(BACON_TYPE_EVAL_COMMAND, NULL);
}

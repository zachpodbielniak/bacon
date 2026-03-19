/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-break-command.c - break builtin: exit from a loop
 *
 * Sets a module-level counter that the shell's loop execution
 * checks after each iteration to implement break N.
 */

#define BACON_COMPILATION
#include "bacon-break-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <stdlib.h>

static gint break_level = 0;	/* 0 = no break requested */

struct _BaconBreakCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconBreakCommand, bacon_break_command, BACON_TYPE_COMMAND)

gint
bacon_break_get_level(void)
{
	return break_level;
}

void
bacon_break_decrement(void)
{
	if (break_level > 0)
		break_level--;
}

void
bacon_break_clear(void)
{
	break_level = 0;
}

static const gchar *
bacon_break_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "break";
}

static const gchar *
bacon_break_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "break [n]";
}

static const gchar *
bacon_break_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Exit from a for, while, or until loop.";
}

static gint
bacon_break_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell,
                        GError      **error)
{
	gint n = 1;

	(void)cmd;
	(void)shell;

	if (argc >= 2) {
		gchar *endptr;
		glong val;

		val = strtol(argv[1], &endptr, 10);
		if (*endptr != '\0') {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "break: %s: numeric argument required",
			            argv[1]);
			return 2;
		}
		n = (gint)val;
	}

	if (n <= 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "break: loop count must be > 0");
		return 1;
	}

	break_level = n;

	return 0;
}

static void
bacon_break_command_class_init(BaconBreakCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_break_command_run;
	cmd_class->get_name  = bacon_break_command_get_name;
	cmd_class->get_usage = bacon_break_command_get_usage;
	cmd_class->get_help  = bacon_break_command_get_help;
}

static void
bacon_break_command_init(BaconBreakCommand *self)
{
	(void)self;
}

BaconBreakCommand *
bacon_break_command_new(void)
{
	return g_object_new(BACON_TYPE_BREAK_COMMAND, NULL);
}

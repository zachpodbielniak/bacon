/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-continue-command.c - continue builtin: skip to next loop iteration
 *
 * Sets a module-level counter that the shell's loop execution
 * checks after each iteration to implement continue N.
 */

#define BACON_COMPILATION
#include "bacon-continue-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <stdlib.h>

static gint continue_level = 0;	/* 0 = no continue requested */

struct _BaconContinueCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconContinueCommand, bacon_continue_command, BACON_TYPE_COMMAND)

gint
bacon_continue_get_level(void)
{
	return continue_level;
}

void
bacon_continue_decrement(void)
{
	if (continue_level > 0)
		continue_level--;
}

void
bacon_continue_clear(void)
{
	continue_level = 0;
}

static const gchar *
bacon_continue_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "continue";
}

static const gchar *
bacon_continue_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "continue [n]";
}

static const gchar *
bacon_continue_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Skip to the next iteration of a for, while, or until loop.";
}

static gint
bacon_continue_command_run(BaconCommand  *cmd,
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
			            "continue: %s: numeric argument required",
			            argv[1]);
			return 2;
		}
		n = (gint)val;
	}

	if (n <= 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "continue: loop count must be > 0");
		return 1;
	}

	continue_level = n;

	return 0;
}

static void
bacon_continue_command_class_init(BaconContinueCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_continue_command_run;
	cmd_class->get_name  = bacon_continue_command_get_name;
	cmd_class->get_usage = bacon_continue_command_get_usage;
	cmd_class->get_help  = bacon_continue_command_get_help;
}

static void
bacon_continue_command_init(BaconContinueCommand *self)
{
	(void)self;
}

BaconContinueCommand *
bacon_continue_command_new(void)
{
	return g_object_new(BACON_TYPE_CONTINUE_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-return-command.c - return builtin: return from a shell function
 *
 * Sets a module-level flag that the shell checks after each command
 * in a function body to implement early return.
 */

#define BACON_COMPILATION
#include "bacon-return-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <stdlib.h>

static gboolean return_requested = FALSE;
static gint return_value = 0;

struct _BaconReturnCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconReturnCommand, bacon_return_command, BACON_TYPE_COMMAND)

gboolean
bacon_return_is_requested(void)
{
	return return_requested;
}

gint
bacon_return_get_value(void)
{
	return return_value;
}

void
bacon_return_clear(void)
{
	return_requested = FALSE;
	return_value = 0;
}

static const gchar *
bacon_return_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "return";
}

static const gchar *
bacon_return_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "return [n]";
}

static const gchar *
bacon_return_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Return from a shell function with exit status n.";
}

static gint
bacon_return_command_run(BaconCommand  *cmd,
                         gint          argc,
                         gchar       **argv,
                         gpointer      shell,
                         GError      **error)
{
	gint code;

	(void)cmd;
	(void)error;

	/* Default to the shell's last exit code ($?) */
	code = bacon_shell_get_last_exit_code(BACON_SHELL(shell));

	if (argc >= 2) {
		gchar *endptr;
		glong val;

		val = strtol(argv[1], &endptr, 10);
		if (*endptr != '\0') {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "return: %s: numeric argument required",
			            argv[1]);
			return 2;
		}
		code = (gint)(val & 0xFF);
	}

	return_requested = TRUE;
	return_value = code;

	return code;
}

static void
bacon_return_command_class_init(BaconReturnCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_return_command_run;
	cmd_class->get_name  = bacon_return_command_get_name;
	cmd_class->get_usage = bacon_return_command_get_usage;
	cmd_class->get_help  = bacon_return_command_get_help;
}

static void
bacon_return_command_init(BaconReturnCommand *self)
{
	(void)self;
}

BaconReturnCommand *
bacon_return_command_new(void)
{
	return g_object_new(BACON_TYPE_RETURN_COMMAND, NULL);
}

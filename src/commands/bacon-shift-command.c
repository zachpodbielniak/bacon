/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-shift-command.c - shift builtin: shift positional parameters
 *
 * shift [n]   shift positional parameters left by n (default 1)
 *
 * Renames $2 -> $1, $3 -> $2, etc., and unsets the old trailing
 * parameters.  Also updates $# accordingly.
 */

#define BACON_COMPILATION
#include "bacon-shift-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <stdlib.h>
#include <string.h>

struct _BaconShiftCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconShiftCommand, bacon_shift_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_shift_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "shift";
}

static const gchar *
bacon_shift_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "shift [n]";
}

static const gchar *
bacon_shift_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Shift positional parameters to the left.";
}

static gint
bacon_shift_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	glong n;
	glong count;
	const gchar *count_str;
	glong i;
	gchar idx_buf[32];

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	if (env == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "shift: no shell environment");
		return 1;
	}

	/* Determine shift count */
	n = 1;
	if (argc >= 2) {
		gchar *endptr;

		n = strtol(argv[1], &endptr, 10);
		if (*endptr != '\0' || n < 0) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "shift: %s: numeric argument required", argv[1]);
			return 1;
		}
	}

	/* Get current $# */
	count_str = bacon_environment_get(env, "#");
	count = (count_str != NULL) ? strtol(count_str, NULL, 10) : 0;

	if (n > count) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "shift: shift count out of range");
		return 1;
	}

	if (n == 0)
		return 0;

	/* Move parameters: $[n+1] -> $1, $[n+2] -> $2, ... */
	for (i = 1; i <= count - n; i++) {
		const gchar *val;
		gchar src_buf[32];

		g_snprintf(src_buf, sizeof(src_buf), "%ld", i + n);
		g_snprintf(idx_buf, sizeof(idx_buf), "%ld", i);

		val = bacon_environment_get(env, src_buf);
		if (val != NULL)
			bacon_environment_set(env, idx_buf, val);
		else
			bacon_environment_unset(env, idx_buf);
	}

	/* Unset the old trailing parameters */
	for (i = count - n + 1; i <= count; i++) {
		g_snprintf(idx_buf, sizeof(idx_buf), "%ld", i);
		bacon_environment_unset(env, idx_buf);
	}

	/* Update $# */
	g_snprintf(idx_buf, sizeof(idx_buf), "%ld", count - n);
	bacon_environment_set(env, "#", idx_buf);

	return 0;
}

static void
bacon_shift_command_class_init(BaconShiftCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_shift_command_run;
	cmd_class->get_name  = bacon_shift_command_get_name;
	cmd_class->get_usage = bacon_shift_command_get_usage;
	cmd_class->get_help  = bacon_shift_command_get_help;
}

static void
bacon_shift_command_init(BaconShiftCommand *self)
{
	(void)self;
}

BaconShiftCommand *
bacon_shift_command_new(void)
{
	return g_object_new(BACON_TYPE_SHIFT_COMMAND, NULL);
}

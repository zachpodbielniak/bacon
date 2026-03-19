/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pwd-command.c - pwd builtin: print working directory
 *
 * Supports:
 *   -L    print logical path from $PWD (default)
 *   -P    print physical path with symlinks resolved
 */

#define BACON_COMPILATION
#include "bacon-pwd-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <unistd.h>
#include <string.h>

struct _BaconPwdCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconPwdCommand, bacon_pwd_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_pwd_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "pwd";
}

static const gchar *
bacon_pwd_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "pwd [-LP]";
}

static const gchar *
bacon_pwd_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Print the current working directory.";
}

static gint
bacon_pwd_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell_ptr,
                      GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gboolean physical = FALSE;
	gint i;

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	/* Parse options */
	for (i = 1; i < argc; i++) {
		const gchar *arg = argv[i];

		if (arg[0] != '-' || arg[1] == '\0')
			break;

		if (g_strcmp0(arg, "--") == 0) {
			i++;
			break;
		}

		{
			const gchar *p;

			for (p = arg + 1; *p != '\0'; p++) {
				switch (*p) {
				case 'L':
					physical = FALSE;
					break;
				case 'P':
					physical = TRUE;
					break;
				default:
					g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
					            "pwd: -%c: invalid option", *p);
					return 1;
				}
			}
		}
	}

	if (physical) {
		gchar *cwd;

		cwd = g_get_current_dir();
		g_print("%s\n", cwd);
		g_free(cwd);
	} else {
		const gchar *pwd;

		pwd = (env != NULL) ? bacon_environment_get(env, "PWD") : NULL;
		if (pwd != NULL) {
			g_print("%s\n", pwd);
		} else {
			/* Fallback to physical if PWD is not set */
			gchar *cwd;

			cwd = g_get_current_dir();
			g_print("%s\n", cwd);
			g_free(cwd);
		}
	}

	return 0;
}

static void
bacon_pwd_command_class_init(BaconPwdCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_pwd_command_run;
	cmd_class->get_name  = bacon_pwd_command_get_name;
	cmd_class->get_usage = bacon_pwd_command_get_usage;
	cmd_class->get_help  = bacon_pwd_command_get_help;
}

static void
bacon_pwd_command_init(BaconPwdCommand *self)
{
	(void)self;
}

BaconPwdCommand *
bacon_pwd_command_new(void)
{
	return g_object_new(BACON_TYPE_PWD_COMMAND, NULL);
}

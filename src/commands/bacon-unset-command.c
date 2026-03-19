/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-unset-command.c - unset builtin: remove variables and functions
 *
 * Supports:
 *   unset VAR       remove a shell variable
 *   unset -v VAR    remove a shell variable (explicit)
 *   unset -f FUNC   remove a shell function
 */

#define BACON_COMPILATION
#include "bacon-unset-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconUnsetCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconUnsetCommand, bacon_unset_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_unset_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "unset";
}

static const gchar *
bacon_unset_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "unset [-fv] name [name ...]";
}

static const gchar *
bacon_unset_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Unset shell variables or functions.";
}

static gint
bacon_unset_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gboolean unset_func = FALSE;
	gint i;

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	/* Parse options */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		const gchar *p;

		if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		}

		for (p = argv[i] + 1; *p != '\0'; p++) {
			switch (*p) {
			case 'f':
				unset_func = TRUE;
				break;
			case 'v':
				unset_func = FALSE;
				break;
			default:
				g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
				            "unset: -%c: invalid option", *p);
				return 2;
			}
		}
		i++;
	}

	if (i >= argc) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "unset: not enough arguments");
		return 1;
	}

	for (; i < argc; i++) {
		if (unset_func) {
			/*
			 * TODO: implement shell function removal once the
			 * function table API is available.  For now, this
			 * is a no-op placeholder.
			 */
			(void)argv[i];
		} else {
			if (env != NULL)
				bacon_environment_unset(env, argv[i]);
			else
				g_unsetenv(argv[i]);
		}
	}

	return 0;
}

static void
bacon_unset_command_class_init(BaconUnsetCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_unset_command_run;
	cmd_class->get_name  = bacon_unset_command_get_name;
	cmd_class->get_usage = bacon_unset_command_get_usage;
	cmd_class->get_help  = bacon_unset_command_get_help;
}

static void
bacon_unset_command_init(BaconUnsetCommand *self)
{
	(void)self;
}

BaconUnsetCommand *
bacon_unset_command_new(void)
{
	return g_object_new(BACON_TYPE_UNSET_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-local-command.c - local builtin: declare function-scoped variables
 *
 * Supports:
 *   local [name[=value] ...]
 *   local -    (save/restore set options -- acknowledged, not yet implemented)
 *
 * Currently sets variables in the global scope.  Proper function-local
 * scoping will be added when the shell has call-frame management.
 */

#define BACON_COMPILATION
#include "bacon-local-command.h"
#include "bacon-declare-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconLocalCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconLocalCommand, bacon_local_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_local_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "local";
}

static const gchar *
bacon_local_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "local [name[=value] ...]";
}

static const gchar *
bacon_local_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Declare function-scoped local variables.";
}

static gint
bacon_local_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gint i;

	(void)cmd;
	(void)error;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	if (argc < 2) {
		/* No arguments -- nothing to do */
		return 0;
	}

	for (i = 1; i < argc; i++) {
		g_autofree gchar *given = NULL;
		gchar *name;
		const gchar *value;

		/* "local -" -- acknowledge but don't implement yet */
		if (g_strcmp0(argv[i], "-") == 0) {
			/* TODO: save/restore shell options on function return */
			continue;
		}

		if (!bacon_shell_read_assignment(shell, argv[i], &name, &given)) {
			g_free(name);
			return 1;
		}
		value = given != NULL ? given : "";

		/* Check readonly before setting */
		if (bacon_declare_is_readonly(name)) {
			g_printerr("local: %s: readonly variable\n", name);
			g_free(name);
			continue;
		}

		/*
		 * Set the variable.  Currently this goes into the global
		 * environment.  When function call frames are implemented,
		 * this should push onto a local scope instead.
		 */
		if (env != NULL)
			bacon_environment_set(env, name, value);
		else
			g_setenv(name, value, TRUE);

		g_free(name);
	}

	return 0;
}

static void
bacon_local_command_class_init(BaconLocalCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_local_command_run;
	cmd_class->get_name  = bacon_local_command_get_name;
	cmd_class->get_usage = bacon_local_command_get_usage;
	cmd_class->get_help  = bacon_local_command_get_help;
}

static void
bacon_local_command_init(BaconLocalCommand *self)
{
	(void)self;
}

BaconLocalCommand *
bacon_local_command_new(void)
{
	return g_object_new(BACON_TYPE_LOCAL_COMMAND, NULL);
}

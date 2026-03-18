/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-unalias-command.c - unalias builtin: remove aliases
 *
 * Usage: unalias [-a] name [name ...]
 *
 *   unalias name     — remove the named alias
 *   unalias -a       — remove all aliases
 */

#define BACON_COMPILATION
#include "bacon-unalias-command.h"
#include "../core/bacon-shell.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconUnaliasCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconUnaliasCommand, bacon_unalias_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_unalias_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "unalias";
}

static const gchar *
bacon_unalias_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "unalias [-a] name [name ...]";
}

static const gchar *
bacon_unalias_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Remove alias definitions.";
}

static gint
bacon_unalias_command_run(BaconCommand  *cmd,
                          gint          argc,
                          gchar       **argv,
                          gpointer      shell,
                          GError      **error)
{
	gint i;
	gint ret = 0;

	(void)cmd;

	if (argc < 2) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "unalias: usage: unalias [-a] name [name ...]");
		return 1;
	}

	if (g_strcmp0(argv[1], "-a") == 0) {
		bacon_shell_clear_aliases(BACON_SHELL(shell));
		return 0;
	}

	for (i = 1; i < argc; i++) {
		if (!bacon_shell_has_alias(BACON_SHELL(shell), argv[i])) {
			g_printerr("unalias: %s: not found\n", argv[i]);
			ret = 1;
		} else {
			bacon_shell_remove_alias(BACON_SHELL(shell), argv[i]);
		}
	}

	return ret;
}

static void
bacon_unalias_command_class_init(BaconUnaliasCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_unalias_command_run;
	cmd_class->get_name  = bacon_unalias_command_get_name;
	cmd_class->get_usage = bacon_unalias_command_get_usage;
	cmd_class->get_help  = bacon_unalias_command_get_help;
}

static void
bacon_unalias_command_init(BaconUnaliasCommand *self)
{
	(void)self;
}

BaconUnaliasCommand *
bacon_unalias_command_new(void)
{
	return g_object_new(BACON_TYPE_UNALIAS_COMMAND, NULL);
}

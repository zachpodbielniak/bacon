/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-builtin-command.c - builtin builtin: execute a shell builtin explicitly
 *
 * Bypasses aliases and functions, running a builtin command directly.
 *
 *   builtin name [args...]   run builtin NAME with ARGS
 */

#define BACON_COMPILATION
#include "bacon-builtin-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <string.h>

struct _BaconBuiltinCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconBuiltinCommand, bacon_builtin_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_builtin_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "builtin";
}

static const gchar *
bacon_builtin_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "builtin name [args ...]";
}

static const gchar *
bacon_builtin_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Execute a shell builtin, bypassing aliases and functions.";
}

/*
 * FindBuiltinCtx:
 *
 * Context for the foreach callback that searches for a builtin by name.
 */
typedef struct
{
	const gchar  *target;
	BaconCommand *found;
} FindBuiltinCtx;

/*
 * find_builtin_cb:
 *
 * GHFunc callback that matches a builtin by name.
 */
static void
find_builtin_cb(gpointer key,
                gpointer value,
                gpointer user_data)
{
	FindBuiltinCtx *ctx;

	ctx = (FindBuiltinCtx *)user_data;
	if (g_strcmp0((const gchar *)key, ctx->target) == 0)
		ctx->found = BACON_COMMAND(value);
}

static gint
bacon_builtin_command_run(BaconCommand  *cmd,
                          gint          argc,
                          gchar       **argv,
                          gpointer      shell_ptr,
                          GError      **error)
{
	BaconShell *shell;
	FindBuiltinCtx ctx;

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;

	if (shell == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "builtin: no shell context");
		return 1;
	}

	if (argc < 2) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "builtin: usage: builtin name [args ...]");
		return 1;
	}

	/* Look up the named builtin */
	ctx.target = argv[1];
	ctx.found = NULL;
	bacon_shell_foreach_builtin(shell, find_builtin_cb, &ctx);

	if (ctx.found == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_NOT_FOUND,
		            "builtin: %s: not a shell builtin", argv[1]);
		return 1;
	}

	/* Execute the builtin with the remaining arguments */
	return bacon_command_run(ctx.found, argc - 1, argv + 1, shell_ptr, error);
}

static void
bacon_builtin_command_class_init(BaconBuiltinCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_builtin_command_run;
	cmd_class->get_name  = bacon_builtin_command_get_name;
	cmd_class->get_usage = bacon_builtin_command_get_usage;
	cmd_class->get_help  = bacon_builtin_command_get_help;
}

static void
bacon_builtin_command_init(BaconBuiltinCommand *self)
{
	(void)self;
}

BaconBuiltinCommand *
bacon_builtin_command_new(void)
{
	return g_object_new(BACON_TYPE_BUILTIN_COMMAND, NULL);
}

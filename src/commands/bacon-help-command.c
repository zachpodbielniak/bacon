/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-help-command.c - help builtin: display builtin help information
 *
 * help         list all builtin commands
 * help CMD     show usage and help for a specific builtin
 */

#define BACON_COMPILATION
#include "bacon-help-command.h"
#include "../core/bacon-shell.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconHelpCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconHelpCommand, bacon_help_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_help_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "help";
}

static const gchar *
bacon_help_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "help [command]";
}

static const gchar *
bacon_help_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Display information about builtin commands.";
}

/*
 * list_builtin_cb:
 *
 * GHFunc callback for bacon_shell_foreach_builtin that prints
 * a one-line summary for each registered builtin.
 */
static void
list_builtin_cb(gpointer key,
                gpointer value,
                gpointer user_data)
{
	const gchar *name;
	BaconCommand *builtin;
	const gchar *help_text;

	(void)user_data;

	name = (const gchar *)key;
	builtin = BACON_COMMAND(value);
	help_text = bacon_command_get_help(builtin);

	g_print("  %-16s %s\n", name, (help_text != NULL) ? help_text : "");
}

/*
 * find_builtin_ctx:
 *
 * Context struct for the find_builtin_cb callback.
 */
typedef struct
{
	const gchar  *target;
	BaconCommand *found;
} FindBuiltinCtx;

/*
 * find_builtin_cb:
 *
 * GHFunc callback that searches for a specific builtin by name.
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
bacon_help_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell_ptr,
                       GError      **error)
{
	BaconShell *shell;

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;

	if (shell == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "help: no shell context");
		return 1;
	}

	if (argc < 2) {
		/* List all builtins */
		g_print("Bacon shell builtins:\n\n");
		bacon_shell_foreach_builtin(shell, list_builtin_cb, NULL);
		g_print("\n");
		return 0;
	}

	/* Show help for a specific builtin */
	{
		FindBuiltinCtx ctx;
		const gchar *usage;
		const gchar *help_text;

		ctx.target = argv[1];
		ctx.found = NULL;
		bacon_shell_foreach_builtin(shell, find_builtin_cb, &ctx);

		if (ctx.found == NULL) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_NOT_FOUND,
			            "help: no help topics match '%s'", argv[1]);
			return 1;
		}

		usage = bacon_command_get_usage(ctx.found);
		help_text = bacon_command_get_help(ctx.found);

		if (usage != NULL)
			g_print("Usage: %s\n", usage);
		if (help_text != NULL)
			g_print("  %s\n", help_text);
	}

	return 0;
}

static void
bacon_help_command_class_init(BaconHelpCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_help_command_run;
	cmd_class->get_name  = bacon_help_command_get_name;
	cmd_class->get_usage = bacon_help_command_get_usage;
	cmd_class->get_help  = bacon_help_command_get_help;
}

static void
bacon_help_command_init(BaconHelpCommand *self)
{
	(void)self;
}

BaconHelpCommand *
bacon_help_command_new(void)
{
	return g_object_new(BACON_TYPE_HELP_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-readonly-command.c - readonly builtin: mark variables as read-only
 *
 * Supports:
 *   readonly [-p] [name[=value] ...]
 *   -p  print all readonly variables
 */

#define BACON_COMPILATION
#include "bacon-readonly-command.h"
#include "bacon-declare-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>

struct _BaconReadonlyCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconReadonlyCommand, bacon_readonly_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_readonly_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "readonly";
}

static const gchar *
bacon_readonly_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "readonly [-p] [name[=value] ...]";
}

static const gchar *
bacon_readonly_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Mark shell variables as read-only.";
}

static gint
bacon_readonly_command_run(BaconCommand  *cmd,
                           gint          argc,
                           gchar       **argv,
                           gpointer      shell_ptr,
                           GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gboolean flag_print = FALSE;
	gint i;
	gint ret = 0;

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
			case 'p':
				flag_print = TRUE;
				break;
			default:
				g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
				            "readonly: -%c: invalid option", *p);
				return 2;
			}
		}
		i++;
	}

	/* No operands or -p: print all readonly variables */
	if (i >= argc || flag_print) {
		if (env != NULL) {
			gchar **strv;
			gchar **p;

			strv = bacon_environment_to_strv(env);
			for (p = strv; p != NULL && *p != NULL; p++) {
				gchar *eq;
				gchar *name;

				eq = strchr(*p, '=');
				if (eq != NULL)
					name = g_strndup(*p, (gsize)(eq - *p));
				else
					name = g_strdup(*p);

				if (bacon_declare_is_readonly(name))
					g_print("readonly %s\n", *p);

				g_free(name);
			}
			g_strfreev(strv);
		}

		/* If -p was given with operands, also check those */
		if (flag_print && i < argc) {
			for (; i < argc; i++) {
				const gchar *val = NULL;

				if (env != NULL)
					val = bacon_environment_get(env, argv[i]);
				if (val == NULL)
					val = g_getenv(argv[i]);

				if (bacon_declare_is_readonly(argv[i])) {
					if (val != NULL)
						g_print("readonly %s=\"%s\"\n",
						        argv[i], val);
					else
						g_print("readonly %s\n",
						        argv[i]);
				}
			}
		}
		return 0;
	}

	/* Process name[=value] operands */
	for (; i < argc; i++) {
		g_autofree gchar *given = NULL;
		gchar *name;
		const gchar *value;

		if (!bacon_shell_read_assignment(shell, argv[i], &name, &given)) {
			ret = 1;
			g_free(name);
			continue;
		}
		value = given;

		/* If already readonly and a new value is given, error */
		if (bacon_declare_is_readonly(name) && value != NULL) {
			g_printerr("readonly: %s: readonly variable\n", name);
			ret = 1;
			g_free(name);
			continue;
		}

		/* Set the value if provided */
		if (value != NULL) {
			if (env != NULL)
				bacon_environment_set(env, name, value);
			else
				g_setenv(name, value, TRUE);
		}

		/* Mark as readonly */
		bacon_declare_set_readonly(name);

		g_free(name);
	}

	return ret;
}

static void
bacon_readonly_command_class_init(BaconReadonlyCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_readonly_command_run;
	cmd_class->get_name  = bacon_readonly_command_get_name;
	cmd_class->get_usage = bacon_readonly_command_get_usage;
	cmd_class->get_help  = bacon_readonly_command_get_help;
}

static void
bacon_readonly_command_init(BaconReadonlyCommand *self)
{
	(void)self;
}

BaconReadonlyCommand *
bacon_readonly_command_new(void)
{
	return g_object_new(BACON_TYPE_READONLY_COMMAND, NULL);
}

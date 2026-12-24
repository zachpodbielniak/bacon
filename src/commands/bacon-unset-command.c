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
 *   unset 'A[SUB]'  remove one element of an array
 *
 * A bare NAME that is no variable is a function.
 */

#define BACON_COMPILATION
#include "bacon-unset-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../core/bacon-parser.h"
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
	return "unset [-fv] name|name[subscript] ...";
}

static const gchar *
bacon_unset_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Unset shell variables or functions.";
}

/*
 * unset_element:
 * @bracket: the "[" in @operand, which is NAME[SUBSCRIPT]
 *
 * Returns: whether the subscript is one; when not, that has been reported
 */
static gboolean
unset_element(BaconEnvironment *env, const gchar *operand, const gchar *bracket)
{
	g_autofree gchar *name = g_strndup(operand, (gsize)(bracket - operand));
	g_autofree gchar *subscript = NULL;
	GPtrArray *array = bacon_environment_get_array(env, name);
	guint index;

	/* The operand has been expanded: up to the last bracket is the key. */
	subscript = g_strndup(bracket + 1, strlen(bracket) - 2);
	if (bacon_environment_get_assoc(env, name) != NULL) {
		bacon_environment_unset_assoc_element(env, name, subscript);
		return TRUE;
	}
	if (g_strcmp0(subscript, "@") == 0 || g_strcmp0(subscript, "*") == 0) {
		bacon_environment_unset_array(env, name);
		return TRUE;
	}
	if (array == NULL)
		return TRUE;
	if (!bacon_parser_eval_subscript(NULL, name, subscript, env, &index))
		return FALSE;
	bacon_environment_unset_array_element(env, name, index);
	return TRUE;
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
	gboolean unset_var = FALSE;
	gint ret = 0;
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
				unset_var = TRUE;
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
		const gchar *bracket = strchr(argv[i], '[');
		gboolean found;

		if (unset_func) {
			if (shell != NULL)
				bacon_shell_remove_function(shell, argv[i]);
			continue;
		}
		if (env == NULL) {
			g_unsetenv(argv[i]);
			continue;
		}
		if (bracket != NULL && bracket > argv[i] && g_str_has_suffix(bracket, "]")) {
			if (!unset_element(env, argv[i], bracket))
				ret = 1;
			continue;
		}
		found = bacon_environment_get(env, argv[i]) != NULL;
		bacon_environment_unset(env, argv[i]);
		found = bacon_environment_unset_array(env, argv[i]) || found;
		if (!found && !unset_var)
			bacon_shell_remove_function(shell, argv[i]);
	}

	return ret;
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

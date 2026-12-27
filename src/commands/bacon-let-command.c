/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-let-command.c - let builtin: evaluate integer arithmetic expressions
 *
 * let "EXPR" [EXPR ...]
 *
 * Evaluates each EXPR as an integer arithmetic expression.
 * Returns 0 if the last expression is non-zero, 1 if zero (like bash).
 *
 * Supported operators (by precedence, lowest first):
 *   ||           logical OR
 *   &&           logical AND
 *   == != < > <= >=   comparison
 *   + -          addition, subtraction
 *   * / %        multiplication, division, modulo
 *   **           exponentiation
 *   ! - (unary)  logical not, negation
 *   ( )          grouping
 *
 * Recursive descent parser.
 */

#define BACON_COMPILATION
#include "bacon-let-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

struct _BaconLetCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconLetCommand, bacon_let_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_let_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "let";
}

static const gchar *
bacon_let_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "let expression [expression ...]";
}

static const gchar *
bacon_let_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Evaluate arithmetic expressions.";
}

static gint
bacon_let_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
	g_autoptr(BaconEnvironment) none = NULL;
	BaconEnvironment *env;
	long long result;
	gint i;

	(void)cmd;

	if (argc < 2) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "let: expression expected");
		return 1;
	}

	if (shell != NULL)
		env = bacon_shell_get_environment(BACON_SHELL(shell));
	else
		env = none = bacon_environment_new();

	result = 0;
	for (i = 1; i < argc; i++) {
		const gchar *problem = bacon_parser_eval_integer(argv[i], env, &result);

		if (problem != NULL) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "let: %s: %s", problem, argv[i]);
			return 1;
		}
	}

	/* bash convention: return 0 if result is non-zero, 1 if zero */
	return (result != 0) ? 0 : 1;
}

static void
bacon_let_command_class_init(BaconLetCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_let_command_run;
	cmd_class->get_name  = bacon_let_command_get_name;
	cmd_class->get_usage = bacon_let_command_get_usage;
	cmd_class->get_help  = bacon_let_command_get_help;
}

static void
bacon_let_command_init(BaconLetCommand *self)
{
	(void)self;
}

BaconLetCommand *
bacon_let_command_new(void)
{
	return g_object_new(BACON_TYPE_LET_COMMAND, NULL);
}

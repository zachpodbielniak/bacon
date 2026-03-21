/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-test-command.c - test/[ builtin: conditional evaluation
 *
 * Usage: test EXPRESSION
 *        [ EXPRESSION ]
 *
 * File tests:
 *   -e FILE   exists
 *   -f FILE   regular file
 *   -d FILE   directory
 *   -r FILE   readable
 *   -w FILE   writable
 *   -x FILE   executable
 *   -s FILE   size > 0
 *   -L FILE   symbolic link
 *   -p FILE   named pipe
 *   -S FILE   socket
 *   -b FILE   block device
 *   -c FILE   character device
 *
 * String tests:
 *   -z STRING   length is zero
 *   -n STRING   length is non-zero
 *   STRING      equivalent to -n STRING
 *   S1 = S2     equal
 *   S1 != S2    not equal
 *   S1 < S2     sorts before
 *   S1 > S2     sorts after
 *
 * Integer tests:
 *   N1 -eq N2   equal
 *   N1 -ne N2   not equal
 *   N1 -lt N2   less than
 *   N1 -gt N2   greater than
 *   N1 -le N2   less or equal
 *   N1 -ge N2   greater or equal
 *
 * Logical:
 *   ! EXPR     negation
 *   EXPR -a EXPR   and
 *   EXPR -o EXPR   or
 *   ( EXPR )   grouping
 */

#define BACON_COMPILATION
#include "bacon-test-command.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

struct _BaconTestCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconTestCommand, bacon_test_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_test_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "test";
}

static const gchar *
bacon_test_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "test EXPRESSION  or  [ EXPRESSION ]";
}

static const gchar *
bacon_test_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Evaluate conditional expression and return 0 (true) or 1 (false).";
}

/* Recursive descent parser for test expressions */

typedef struct {
	gchar **argv;
	gint    argc;
	gint    pos;
} TestCtx;

static gboolean eval_expr(TestCtx *ctx);

static const gchar *
peek(TestCtx *ctx)
{
	if (ctx->pos >= ctx->argc)
		return NULL;
	return ctx->argv[ctx->pos];
}

static const gchar *
advance(TestCtx *ctx)
{
	if (ctx->pos >= ctx->argc)
		return NULL;
	return ctx->argv[ctx->pos++];
}

static gboolean
test_file(const gchar *op,
          const gchar *path)
{
	struct stat st;

	if (g_strcmp0(op, "-e") == 0)
		return (stat(path, &st) == 0);
	if (g_strcmp0(op, "-f") == 0)
		return (stat(path, &st) == 0 && S_ISREG(st.st_mode));
	if (g_strcmp0(op, "-d") == 0)
		return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
	if (g_strcmp0(op, "-r") == 0)
		return (access(path, R_OK) == 0);
	if (g_strcmp0(op, "-w") == 0)
		return (access(path, W_OK) == 0);
	if (g_strcmp0(op, "-x") == 0)
		return (access(path, X_OK) == 0);
	if (g_strcmp0(op, "-s") == 0)
		return (stat(path, &st) == 0 && st.st_size > 0);
	if (g_strcmp0(op, "-L") == 0 || g_strcmp0(op, "-h") == 0)
		return (lstat(path, &st) == 0 && S_ISLNK(st.st_mode));
	if (g_strcmp0(op, "-p") == 0)
		return (stat(path, &st) == 0 && S_ISFIFO(st.st_mode));
	if (g_strcmp0(op, "-S") == 0)
		return (stat(path, &st) == 0 && S_ISSOCK(st.st_mode));
	if (g_strcmp0(op, "-b") == 0)
		return (stat(path, &st) == 0 && S_ISBLK(st.st_mode));
	if (g_strcmp0(op, "-c") == 0)
		return (stat(path, &st) == 0 && S_ISCHR(st.st_mode));

	return FALSE;
}

static gboolean
eval_primary(TestCtx *ctx)
{
	const gchar *tok;
	const gchar *next;

	tok = advance(ctx);
	if (tok == NULL)
		return FALSE;

	/* negation */
	if (g_strcmp0(tok, "!") == 0)
		return !eval_primary(ctx);

	/* grouping */
	if (g_strcmp0(tok, "(") == 0) {
		gboolean result;

		result = eval_expr(ctx);
		if (peek(ctx) != NULL && g_strcmp0(peek(ctx), ")") == 0)
			advance(ctx);
		return result;
	}

	/* unary file tests */
	if (tok[0] == '-' && tok[1] != '\0' && tok[2] == '\0') {
		gchar flag = tok[1];

		if (flag == 'e' || flag == 'f' || flag == 'd' ||
		    flag == 'r' || flag == 'w' || flag == 'x' ||
		    flag == 's' || flag == 'L' || flag == 'h' ||
		    flag == 'p' || flag == 'S' || flag == 'b' ||
		    flag == 'c')
		{
			const gchar *path;

			path = advance(ctx);
			if (path == NULL)
				return FALSE;
			return test_file(tok, path);
		}

		/* -z and -n string tests */
		if (flag == 'z') {
			const gchar *s;

			s = advance(ctx);
			return (s == NULL || s[0] == '\0');
		}
		if (flag == 'n') {
			const gchar *s;

			s = advance(ctx);
			return (s != NULL && s[0] != '\0');
		}
	}

	/* Check for binary operators */
	next = peek(ctx);
	if (next != NULL) {
		/* String comparisons */
		if (g_strcmp0(next, "=") == 0 || g_strcmp0(next, "==") == 0) {
			const gchar *rhs;

			advance(ctx);
			rhs = advance(ctx);
			return (g_strcmp0(tok, rhs) == 0);
		}
		if (g_strcmp0(next, "!=") == 0) {
			const gchar *rhs;

			advance(ctx);
			rhs = advance(ctx);
			return (g_strcmp0(tok, rhs) != 0);
		}
		if (g_strcmp0(next, "<") == 0) {
			const gchar *rhs;

			advance(ctx);
			rhs = advance(ctx);
			return (g_strcmp0(tok, rhs) < 0);
		}
		if (g_strcmp0(next, ">") == 0) {
			const gchar *rhs;

			advance(ctx);
			rhs = advance(ctx);
			return (g_strcmp0(tok, rhs) > 0);
		}

		/* Integer comparisons */
		if (g_strcmp0(next, "-eq") == 0 || g_strcmp0(next, "-ne") == 0 ||
		    g_strcmp0(next, "-lt") == 0 || g_strcmp0(next, "-gt") == 0 ||
		    g_strcmp0(next, "-le") == 0 || g_strcmp0(next, "-ge") == 0)
		{
			const gchar *rhs;
			glong a;
			glong b;

			advance(ctx);
			rhs = advance(ctx);
			if (rhs == NULL)
				return FALSE;

			a = strtol(tok, NULL, 10);
			b = strtol(rhs, NULL, 10);

			if (g_strcmp0(next, "-eq") == 0) return (a == b);
			if (g_strcmp0(next, "-ne") == 0) return (a != b);
			if (g_strcmp0(next, "-lt") == 0) return (a < b);
			if (g_strcmp0(next, "-gt") == 0) return (a > b);
			if (g_strcmp0(next, "-le") == 0) return (a <= b);
			if (g_strcmp0(next, "-ge") == 0) return (a >= b);
		}
	}

	/* bare string: true if non-empty */
	return (tok[0] != '\0');
}

/*
 * Recursive descent: -a binds tighter than -o (bash precedence).
 *   eval_expr  →  eval_or
 *   eval_or    →  eval_and ( "-o" eval_and )*
 *   eval_and   →  eval_primary ( "-a" eval_primary )*
 */
static gboolean
eval_and(TestCtx *ctx)
{
	gboolean result;

	result = eval_primary(ctx);

	while (peek(ctx) != NULL && g_strcmp0(peek(ctx), "-a") == 0) {
		gboolean rhs;

		advance(ctx);
		rhs = eval_primary(ctx);
		result = result && rhs;
	}

	return result;
}

static gboolean
eval_expr(TestCtx *ctx)
{
	gboolean result;

	result = eval_and(ctx);

	while (peek(ctx) != NULL && g_strcmp0(peek(ctx), "-o") == 0) {
		gboolean rhs;

		advance(ctx);
		rhs = eval_and(ctx);
		result = result || rhs;
	}

	return result;
}

static gint
bacon_test_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	TestCtx ctx;
	gboolean is_bracket;
	gboolean result;

	(void)cmd;
	(void)shell;
	(void)error;

	is_bracket = (g_strcmp0(argv[0], "[") == 0);

	if (is_bracket) {
		if (argc < 2 || g_strcmp0(argv[argc - 1], "]") != 0) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "[: missing closing ]");
			return 2;
		}
		/* Skip [ and ] */
		ctx.argv = argv + 1;
		ctx.argc = argc - 2;
	} else {
		/* Skip "test" */
		ctx.argv = argv + 1;
		ctx.argc = argc - 1;
	}

	ctx.pos = 0;

	/* Empty expression is false */
	if (ctx.argc == 0)
		return 1;

	result = eval_expr(&ctx);

	return result ? 0 : 1;
}

static void
bacon_test_command_class_init(BaconTestCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_test_command_run;
	cmd_class->get_name  = bacon_test_command_get_name;
	cmd_class->get_usage = bacon_test_command_get_usage;
	cmd_class->get_help  = bacon_test_command_get_help;
}

static void
bacon_test_command_init(BaconTestCommand *self)
{
	(void)self;
}

BaconTestCommand *
bacon_test_command_new(void)
{
	return g_object_new(BACON_TYPE_TEST_COMMAND, NULL);
}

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
 *
 * With up to four arguments their number decides what each of them is, as
 * POSIX has it: in [ "$x" = y ] the first is a string whatever it reads.
 * The status is 2 when the arguments are not an expression.
 */

#define BACON_COMPILATION
#include "bacon-test-command.h"
#include "../core/bacon-cond-private.h"
#include "../core/bacon-shell.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>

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

typedef struct {
	gchar           **argv;
	gint              argc;
	gint              pos;
	BaconEnvironment *env;
	gboolean          error; /* it has been reported */
} TestCtx;

static gboolean eval_expr(TestCtx *ctx);

static gboolean
fail(TestCtx *ctx, const gchar *text, const gchar *message)
{
	if (!ctx->error)
		g_printerr("bacon: test: %s: %s\n", text, message);
	ctx->error = TRUE;
	return FALSE;
}

/* The argument @offset after the next one, or NULL. */
static const gchar *
peek(TestCtx *ctx, gint offset)
{
	return ctx->pos + offset < ctx->argc ? ctx->argv[ctx->pos + offset] : NULL;
}

static gboolean
is_unary(const gchar *op)
{
	return op[0] == '-' && op[1] != '\0' && op[2] == '\0' &&
	       strchr("nzvtrwxLhaefdspSbc", op[1]) != NULL;
}

static gboolean
is_binary(const gchar *op)
{
	static const gchar *const ops[] = {
		"=", "==", "!=", "<", ">", "-eq", "-ne", "-lt", "-gt", "-le", "-ge",
		"-nt", "-ot", "-ef", NULL
	};

	return op != NULL && g_strv_contains(ops, op);
}

static glong
to_integer(TestCtx *ctx, const gchar *text)
{
	gchar *end;
	glong value;

	errno = 0;
	value = strtol(text, &end, 10);
	if (end == text || end[strspn(end, " \t")] != '\0' || errno != 0)
		fail(ctx, text, "integer expression expected");
	return value;
}

/* -nt, -ot and -ef; a file that is not there is older than any other. */
static gboolean
compare_files(const gchar *left, gchar op, const gchar *right)
{
	struct stat a;
	struct stat b;
	gboolean have_a = stat(left, &a) == 0;
	gboolean have_b = stat(right, &b) == 0;
	gint order;

	if (op == 'e')
		return have_a && have_b && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
	if (!have_a || !have_b)
		return op == 'n' ? have_a && !have_b : have_b && !have_a;
	order = a.st_mtim.tv_sec != b.st_mtim.tv_sec ?
	        (a.st_mtim.tv_sec > b.st_mtim.tv_sec ? 1 : -1) :
	        (a.st_mtim.tv_nsec > b.st_mtim.tv_nsec) -
	        (a.st_mtim.tv_nsec < b.st_mtim.tv_nsec);
	return op == 'n' ? order > 0 : order < 0;
}

static gboolean
eval_binary(TestCtx *ctx, const gchar *left, const gchar *op, const gchar *right)
{
	glong a;
	glong b;

	switch (op[0]) {
	case '=': return strcmp(left, right) == 0;
	case '!': return strcmp(left, right) != 0;
	case '<': return strcmp(left, right) < 0;
	case '>': return strcmp(left, right) > 0;
	default:  break;
	}
	if (strcmp(op, "-nt") == 0 || strcmp(op, "-ot") == 0 || strcmp(op, "-ef") == 0)
		return compare_files(left, op[1], right);

	a = to_integer(ctx, left);
	b = to_integer(ctx, right);
	if (ctx->error)
		return FALSE;
	switch (op[1]) {
	case 'e': return a == b;
	case 'n': return a != b;
	case 'l': return op[2] == 't' ? a < b : a <= b;
	default:  return op[2] == 't' ? a > b : a >= b;
	}
}

/*
 * eval_primary:
 *
 * ( EXPR ), ! EXPR, -X WORD, WORD OP WORD or WORD.  An operator between two
 * words wins over what the first of them reads.
 */
static gboolean
eval_primary(TestCtx *ctx)
{
	const gchar *tok = peek(ctx, 0);
	gboolean result;

	if (ctx->error)
		return FALSE;
	if (tok == NULL)
		return fail(ctx, ctx->argv[ctx->argc - 1], "argument expected");

	if (is_binary(peek(ctx, 1)) && peek(ctx, 2) != NULL) {
		ctx->pos += 3;
		return eval_binary(ctx, tok, ctx->argv[ctx->pos - 2],
		                   ctx->argv[ctx->pos - 1]);
	}
	ctx->pos++;
	if (strcmp(tok, "!") == 0 && peek(ctx, 0) != NULL)
		return !eval_primary(ctx);
	if (strcmp(tok, "(") == 0 && peek(ctx, 0) != NULL) {
		result = eval_expr(ctx);
		if (g_strcmp0(peek(ctx, 0), ")") != 0)
			return fail(ctx, tok, "`)' expected");
		ctx->pos++;
		return result;
	}
	if (is_unary(tok) && peek(ctx, 0) != NULL)
		return bacon_cond_test_unary(ctx->env, tok[1], ctx->argv[ctx->pos++]);

	/* bare string: true if non-empty */
	return tok[0] != '\0';
}

/*
 * Recursive descent: -a binds tighter than -o (bash precedence).
 *   eval_expr  →  eval_and ( "-o" eval_and )*
 *   eval_and   →  eval_primary ( "-a" eval_primary )*
 */
static gboolean
eval_and(TestCtx *ctx)
{
	gboolean result = eval_primary(ctx);

	while (g_strcmp0(peek(ctx, 0), "-a") == 0) {
		ctx->pos++;
		result = eval_primary(ctx) && result;
	}
	return result;
}

static gboolean
eval_expr(TestCtx *ctx)
{
	gboolean result = eval_and(ctx);

	while (g_strcmp0(peek(ctx, 0), "-o") == 0) {
		ctx->pos++;
		result = eval_and(ctx) || result;
	}
	return result;
}

/*
 * eval_counted:
 *
 * The @argc arguments at @argv, by their number.
 */
static gboolean
eval_counted(TestCtx *ctx, gchar **argv, gint argc)
{
	TestCtx rest;
	gboolean result;

	if (argc == 0)
		return FALSE;
	if (argc == 1)
		return argv[0][0] != '\0';
	if (argc == 2) {
		if (strcmp(argv[0], "!") == 0)
			return argv[1][0] == '\0';
		if (is_unary(argv[0]))
			return bacon_cond_test_unary(ctx->env, argv[0][1], argv[1]);
		return fail(ctx, argv[0], "unary operator expected");
	}
	if (argc == 3) {
		if (is_binary(argv[1]))
			return eval_binary(ctx, argv[0], argv[1], argv[2]);
		if (strcmp(argv[1], "-a") == 0)
			return argv[0][0] != '\0' && argv[2][0] != '\0';
		if (strcmp(argv[1], "-o") == 0)
			return argv[0][0] != '\0' || argv[2][0] != '\0';
	}
	if (argc <= 4 && strcmp(argv[0], "!") == 0)
		return !eval_counted(ctx, argv + 1, argc - 1);
	if (argc <= 4 && strcmp(argv[0], "(") == 0 && strcmp(argv[argc - 1], ")") == 0)
		return eval_counted(ctx, argv + 1, argc - 2);
	if (argc == 3)
		return fail(ctx, argv[1], "binary operator expected");

	rest = *ctx;
	rest.argv = argv;
	rest.argc = argc;
	rest.pos = 0;
	result = eval_expr(&rest);
	if (rest.pos < argc)
		fail(&rest, argv[rest.pos], "too many arguments");
	ctx->error = rest.error;
	return result;
}

static gint
bacon_test_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	TestCtx ctx = { NULL, 0, 0, NULL, FALSE };
	gboolean result;

	(void)cmd;

	argv++;
	argc--;
	if (g_strcmp0(argv[-1], "[") == 0) {
		if (argc < 1 || g_strcmp0(argv[argc - 1], "]") != 0) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "[: missing closing ]");
			return 2;
		}
		argc--;
	}

	if (shell != NULL)
		ctx.env = bacon_shell_get_environment(BACON_SHELL(shell));
	result = eval_counted(&ctx, argv, argc);
	if (ctx.error)
		return 2;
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

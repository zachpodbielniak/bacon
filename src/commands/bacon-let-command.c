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

/* ---- Recursive descent parser ---- */

typedef struct
{
	const gchar *pos;
	gboolean     error;
} Parser;

static glong parse_or(Parser *p);

static void
skip_whitespace(Parser *p)
{
	while (*p->pos == ' ' || *p->pos == '\t')
		p->pos++;
}

static glong
parse_number(Parser *p)
{
	glong val;
	gchar *end;

	skip_whitespace(p);

	if (*p->pos == '\0') {
		p->error = TRUE;
		return 0;
	}

	val = strtol(p->pos, &end, 0);
	if (end == p->pos) {
		p->error = TRUE;
		return 0;
	}
	p->pos = end;
	return val;
}

/*
 * parse_primary: number | '(' expr ')' | '!' primary | '-' primary
 */
static glong
parse_primary(Parser *p)
{
	glong val;

	skip_whitespace(p);

	if (p->error)
		return 0;

	if (*p->pos == '(') {
		p->pos++;
		val = parse_or(p);
		skip_whitespace(p);
		if (*p->pos == ')')
			p->pos++;
		else
			p->error = TRUE;
		return val;
	}

	if (*p->pos == '!') {
		p->pos++;
		/* Make sure it's not != */
		if (*p->pos == '=') {
			/* Backtrack; this shouldn't happen at primary level */
			p->pos--;
			return parse_number(p);
		}
		val = parse_primary(p);
		return !val ? 1 : 0;
	}

	if (*p->pos == '-' && (isdigit((unsigned char)p->pos[1]) ||
	                        p->pos[1] == '(' ||
	                        p->pos[1] == ' ')) {
		p->pos++;
		val = parse_primary(p);
		return -val;
	}

	return parse_number(p);
}

/*
 * parse_power: primary ('**' primary)*
 * Right-associative.
 */
static glong
parse_power(Parser *p)
{
	glong base;
	glong exp_val;
	glong result;
	glong i;

	base = parse_primary(p);
	skip_whitespace(p);

	if (p->pos[0] == '*' && p->pos[1] == '*') {
		p->pos += 2;
		exp_val = parse_power(p); /* right-associative */

		result = 1;
		if (exp_val < 0)
			return 0; /* integer power: negative exponent -> 0 */
		for (i = 0; i < exp_val; i++)
			result *= base;
		return result;
	}

	return base;
}

/*
 * parse_mul: power (('*' | '/' | '%') power)*
 */
static glong
parse_mul(Parser *p)
{
	glong val;
	glong rhs;

	val = parse_power(p);

	for (;;) {
		skip_whitespace(p);
		if (p->error)
			return val;

		if (*p->pos == '*' && p->pos[1] != '*') {
			p->pos++;
			rhs = parse_power(p);
			val *= rhs;
		} else if (*p->pos == '/') {
			p->pos++;
			rhs = parse_power(p);
			if (rhs == 0) {
				p->error = TRUE;
				return 0;
			}
			val /= rhs;
		} else if (*p->pos == '%') {
			p->pos++;
			rhs = parse_power(p);
			if (rhs == 0) {
				p->error = TRUE;
				return 0;
			}
			val %= rhs;
		} else {
			break;
		}
	}

	return val;
}

/*
 * parse_add: mul (('+' | '-') mul)*
 */
static glong
parse_add(Parser *p)
{
	glong val;
	glong rhs;

	val = parse_mul(p);

	for (;;) {
		skip_whitespace(p);
		if (p->error)
			return val;

		if (*p->pos == '+') {
			p->pos++;
			rhs = parse_mul(p);
			val += rhs;
		} else if (*p->pos == '-') {
			p->pos++;
			rhs = parse_mul(p);
			val -= rhs;
		} else {
			break;
		}
	}

	return val;
}

/*
 * parse_comparison: add (('==' | '!=' | '<=' | '>=' | '<' | '>') add)*
 */
static glong
parse_comparison(Parser *p)
{
	glong val;
	glong rhs;

	val = parse_add(p);

	for (;;) {
		skip_whitespace(p);
		if (p->error)
			return val;

		if (p->pos[0] == '=' && p->pos[1] == '=') {
			p->pos += 2;
			rhs = parse_add(p);
			val = (val == rhs) ? 1 : 0;
		} else if (p->pos[0] == '!' && p->pos[1] == '=') {
			p->pos += 2;
			rhs = parse_add(p);
			val = (val != rhs) ? 1 : 0;
		} else if (p->pos[0] == '<' && p->pos[1] == '=') {
			p->pos += 2;
			rhs = parse_add(p);
			val = (val <= rhs) ? 1 : 0;
		} else if (p->pos[0] == '>' && p->pos[1] == '=') {
			p->pos += 2;
			rhs = parse_add(p);
			val = (val >= rhs) ? 1 : 0;
		} else if (p->pos[0] == '<') {
			p->pos++;
			rhs = parse_add(p);
			val = (val < rhs) ? 1 : 0;
		} else if (p->pos[0] == '>') {
			p->pos++;
			rhs = parse_add(p);
			val = (val > rhs) ? 1 : 0;
		} else {
			break;
		}
	}

	return val;
}

/*
 * parse_and: comparison ('&&' comparison)*
 */
static glong
parse_and(Parser *p)
{
	glong val;
	glong rhs;

	val = parse_comparison(p);

	for (;;) {
		skip_whitespace(p);
		if (p->error)
			return val;

		if (p->pos[0] == '&' && p->pos[1] == '&') {
			p->pos += 2;
			rhs = parse_comparison(p);
			val = (val && rhs) ? 1 : 0;
		} else {
			break;
		}
	}

	return val;
}

/*
 * parse_or: and ('||' and)*
 */
static glong
parse_or(Parser *p)
{
	glong val;
	glong rhs;

	val = parse_and(p);

	for (;;) {
		skip_whitespace(p);
		if (p->error)
			return val;

		if (p->pos[0] == '|' && p->pos[1] == '|') {
			p->pos += 2;
			rhs = parse_and(p);
			val = (val || rhs) ? 1 : 0;
		} else {
			break;
		}
	}

	return val;
}

static glong
evaluate_expression(const gchar *expr,
                    gboolean    *parse_error)
{
	Parser p;
	glong result;

	p.pos = expr;
	p.error = FALSE;

	result = parse_or(&p);
	skip_whitespace(&p);

	if (p.error || *p.pos != '\0') {
		*parse_error = TRUE;
		return 0;
	}

	*parse_error = FALSE;
	return result;
}

static gint
bacon_let_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
	glong result;
	gboolean parse_error;
	gint i;

	(void)cmd;
	(void)shell;

	if (argc < 2) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "let: expression expected");
		return 1;
	}

	result = 0;
	for (i = 1; i < argc; i++) {
		result = evaluate_expression(argv[i], &parse_error);
		if (parse_error) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "let: syntax error in expression: %s",
			            argv[i]);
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

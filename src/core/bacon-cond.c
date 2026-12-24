/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-cond.c - The expression of an extended test, [[ ]] */

#define _GNU_SOURCE /* FNM_EXTMATCH */
#define BACON_COMPILATION
#include "bacon-cond-private.h"
#include "bacon-scan-private.h"
#include "../boxed/bacon-token.h"

#include <fnmatch.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * The text was expanded first and split after, so "&&", "=" or ")" in the
 * value of a variable was read as part of the expression, and a value that
 * ended in "|| a" made a test true.  The source is split now, and each
 * operand is expanded on its own when the test needs it.
 */

/* Deeper than any person nests parentheses; each level is a stack frame. */
#define COND_MAX_DEPTH (200)

typedef struct {
	const gchar      *p;      /* what has not been read yet */
	BaconParser      *parser;
	BaconEnvironment *env;
	const gchar      *error;  /* why the expression is not one, or NULL */
	guint             depth;
} Cond;

/* What an operand is read as. */
typedef enum {
	OPERAND_STRING,
	OPERAND_PATTERN,
	OPERAND_REGEX
} OperandKind;

static gboolean cond_or (Cond *cond, gboolean run);

/*
 * operand_end:
 *
 * @p is where an operand may start.  Returns the position after it, which
 * is @p when an operator or the end stands there.
 */
static const gchar *
operand_end(const gchar *p, OperandKind kind)
{
	const gchar *start = p;

	while (*p != '\0' && !g_ascii_isspace(*p)) {
		const gchar *end = bacon_scan_substitution(p, FALSE);

		if (end != NULL) {
			p = end;
		} else if (*p == '\'' || *p == '"') {
			p = bacon_scan_quoted(p);
		} else if (*p == '\\' && p[1] != '\0') {
			p += 2;
		} else if (*p == '(' &&
		           (kind == OPERAND_REGEX ||
		            (kind == OPERAND_PATTERN && p > start &&
		             strchr("?*+@!", p[-1]) != NULL)) &&
		           (end = bacon_scan_pattern(p)) != NULL) {
			p = end + 1; /* a group, whatever stands in it */
		} else if (*p == '|' && kind == OPERAND_REGEX) {
			p++;
		} else if (strchr("()<>&|;", *p) != NULL) {
			break;
		} else {
			p++;
		}
	}
	return p;
}

/* Whether the operator @op is what comes next. */
static gboolean
at_operator(Cond *cond, const gchar *op)
{
	cond->p += strspn(cond->p, " \t\r\n");
	return strncmp(cond->p, op, strlen(op)) == 0;
}

/*
 * add_text:
 *
 * Adds @length bytes of @text to an operand.  What was quoted stands for
 * itself, so in a pattern or a regular expression it is escaped.
 */
static void
add_text(GString *out, const gchar *text, gsize length, gboolean quoted,
         OperandKind kind)
{
	gsize i;

	for (i = 0; i < length; i++) {
		if (quoted && kind != OPERAND_STRING &&
		    g_ascii_ispunct(text[i]) && text[i] != '_')
			g_string_append_c(out, '\\');
		g_string_append_c(out, text[i]);
	}
}

/*
 * add_expansion:
 *
 * Adds the value of the expansion from @p to @end.
 */
static void
add_expansion(Cond *cond, GString *out, const gchar *p, const gchar *end,
              gboolean quoted, OperandKind kind)
{
	g_autofree gchar *source = NULL;
	g_autofree gchar *value = NULL;

	/* The expander reads an apostrophe in ${x:-it's} by the quotes
	 * around it, so it gets them; its result has them too. */
	source = g_strdup_printf(quoted ? "\"%.*s\"" : "%.*s", (gint)(end - p), p);
	value = bacon_parser_expand_variables(cond->parser, source, cond->env);
	if (value == NULL)
		return;
	if (quoted)
		add_text(out, value + 1, strlen(value) - 2, TRUE, kind);
	else
		add_text(out, value, strlen(value), FALSE, kind);
}

/*
 * expand_operand:
 *
 * Expands the operand from @p to @end.  Nothing is split or globbed, and a
 * value adds no quotes, operators or expansions of its own.
 */
static gchar *
expand_operand(Cond *cond, const gchar *p, const gchar *end, OperandKind kind)
{
	GString *out = g_string_new(NULL);
	gboolean in_dquote = FALSE;

	/* ~ and ~/path */
	if (*p == '~') {
		const gchar *rest = p + 1;

		while (rest < end && (g_ascii_isalnum(*rest) || strchr("_-.+", *rest) != NULL))
			rest++;
		if (rest == end || *rest == '/') {
			g_autofree gchar *source = g_strndup(p, (gsize)(rest - p));
			g_autofree gchar *home = bacon_parser_expand_tilde(cond->parser, source);

			add_text(out, home, strlen(home), TRUE, kind);
			p = rest;
		}
	}

	while (p < end) {
		const gchar *next;

		if (*p == '"') {
			in_dquote = !in_dquote;
			p++;
		} else if (*p == '\'' && !in_dquote) {
			next = bacon_scan_quoted(p);
			add_text(out, p + 1, (gsize)(next - p) - 2, TRUE, kind);
			p = next;
		} else if (*p == '$' && p[1] == '\'' && !in_dquote) {
			g_autofree gchar *source = NULL;
			g_autoptr(GPtrArray) tokens = NULL;

			/* $'...': the tokenizer knows its escapes */
			for (next = p + 2; next < end && *next != '\''; next++) {
				if (*next == '\\' && next + 1 < end)
					next++;
			}
			if (next < end)
				next++;
			source = g_strndup(p, (gsize)(next - p));
			tokens = bacon_parser_tokenize(cond->parser, source);
			if (tokens != NULL && tokens->len > 0) {
				BaconToken *token = g_ptr_array_index(tokens, 0);

				add_text(out, token->text, strlen(token->text), TRUE, kind);
			}
			p = next;
		} else if (*p == '$' && p[1] == '"' && !in_dquote) {
			p++;
		} else if ((next = bacon_scan_expansion(p, in_dquote)) != NULL) {
			add_expansion(cond, out, p, next, in_dquote, kind);
			p = next;
		} else if (*p == '\\' && p + 1 < end &&
		           (!in_dquote || strchr("$`\"\\\n", p[1]) != NULL)) {
			if (p[1] != '\n')
				add_text(out, p + 1, 1, TRUE, kind);
			p += 2;
		} else {
			add_text(out, p, 1, in_dquote, kind);
			p++;
		}
	}
	return g_string_free(out, FALSE);
}

/*
 * next_operand:
 *
 * Reads an operand, and expands it when @run is set: one after "&&" that
 * is not reached must not run its command substitutions.
 */
static gchar *
next_operand(Cond *cond, gboolean run, OperandKind kind)
{
	const gchar *start;

	cond->p += strspn(cond->p, " \t\r\n");
	start = cond->p;
	cond->p = operand_end(start, kind);
	if (cond->p == start) {
		if (cond->error == NULL)
			cond->error = "an operand is missing";
		return g_strdup("");
	}
	return run ? expand_operand(cond, start, cond->p, kind) : g_strdup("");
}

/*
 * bacon_cond_expand:
 * @source: a word, or the pattern of ${x#pattern} or of a case command
 * @pattern: whether what was quoted in it is to match itself only
 *
 * Returns: (transfer full): the word, expanded and without its quotes
 */
gchar *
bacon_cond_expand(BaconParser *parser, BaconEnvironment *env,
                  const gchar *source, gboolean pattern)
{
	Cond cond = { NULL, NULL, NULL, NULL, 0 };

	cond.parser = parser;
	cond.env = env;
	return expand_operand(&cond, source, source + strlen(source),
	                      pattern ? OPERAND_PATTERN : OPERAND_STRING);
}

/* Whether the variable or array @name is set. */
gboolean
bacon_cond_is_set(BaconEnvironment *env, const gchar *name)
{
	return bacon_environment_get(env, name) != NULL ||
	       bacon_environment_get_array(env, name) != NULL ||
	       bacon_environment_get_assoc(env, name) != NULL;
}

/* The tests of one operand, for [[ ]] and for the test builtin. */
gboolean
bacon_cond_test_unary(BaconEnvironment *env, gchar op, const gchar *operand)
{
	struct stat st;
	gboolean found;

	switch (op) {
	case 'n': return operand[0] != '\0';
	case 'z': return operand[0] == '\0';
	case 'v': return env != NULL && bacon_cond_is_set(env, operand);
	case 't': return isatty(atoi(operand));
	case 'r': return access(operand, R_OK) == 0;
	case 'w': return access(operand, W_OK) == 0;
	case 'x': return access(operand, X_OK) == 0;
	case 'L':
	case 'h': return lstat(operand, &st) == 0 && S_ISLNK(st.st_mode);
	default:  break;
	}

	found = stat(operand, &st) == 0;
	switch (op) {
	case 'a':
	case 'e': return found;
	case 'f': return found && S_ISREG(st.st_mode);
	case 'd': return found && S_ISDIR(st.st_mode);
	case 's': return found && st.st_size > 0;
	case 'p': return found && S_ISFIFO(st.st_mode);
	case 'S': return found && S_ISSOCK(st.st_mode);
	case 'b': return found && S_ISBLK(st.st_mode);
	case 'c': return found && S_ISCHR(st.st_mode);
	default:  return FALSE;
	}
}

/*
 * test_regex:
 *
 * Matches @subject and keeps the groups in BASH_REMATCH, and in
 * BASH_REMATCH_0 and on as before there was an array.
 */
static gboolean
test_regex(Cond *cond, const gchar *subject, const gchar *pattern)
{
	g_autoptr(GRegex) regex = NULL;
	g_autoptr(GMatchInfo) match = NULL;
	g_autoptr(GPtrArray) groups = g_ptr_array_new_with_free_func(g_free);
	GRegexCompileFlags flags = G_REGEX_DOTALL | G_REGEX_DOLLAR_ENDONLY;
	gboolean result;
	gint i;

	if (!g_utf8_validate(subject, -1, NULL) || !g_utf8_validate(pattern, -1, NULL))
		flags |= G_REGEX_RAW;
	regex = g_regex_new(pattern, flags, 0, NULL);
	if (regex == NULL) {
		cond->error = "invalid regular expression";
		return FALSE;
	}

	result = g_regex_match(regex, subject, 0, &match);
	for (i = 0; i < (result ? g_match_info_get_match_count(match) : 0); i++) {
		gchar *group = g_match_info_fetch(match, i);

		g_ptr_array_add(groups, group != NULL ? group : g_strdup(""));
	}
	bacon_environment_set_array(cond->env, "BASH_REMATCH", groups);
	for (i = 0; ; i++) {
		g_autofree gchar *name = g_strdup_printf("BASH_REMATCH_%d", i);

		if ((guint)i < groups->len)
			bacon_environment_set(cond->env, name, g_ptr_array_index(groups, i));
		else if (bacon_environment_get(cond->env, name) != NULL)
			bacon_environment_unset(cond->env, name);
		else
			break;
	}
	return result;
}

/*
 * cond_primary:
 *
 * ( EXPR ), ! EXPR, -X WORD, WORD OP WORD or WORD.
 */
static gboolean
cond_primary(Cond *cond, gboolean run)
{
	static const gchar *const integer_ops[] = {
		"-eq", "-ne", "-lt", "-le", "-gt", "-ge", NULL
	};
	g_autofree gchar *left = NULL;
	g_autofree gchar *right = NULL;
	g_autofree gchar *op = NULL;
	const gchar *start;
	const gchar *end;
	gint order;
	guint i;

	if (cond->error != NULL)
		return FALSE;
	if (at_operator(cond, "(")) {
		gboolean result;

		if (++cond->depth > COND_MAX_DEPTH) {
			cond->error = "too many parentheses";
			return FALSE;
		}
		cond->p++;
		result = cond_or(cond, run);
		if (cond->error == NULL && !at_operator(cond, ")"))
			cond->error = "a ')' is missing";
		if (cond->error == NULL)
			cond->p++;
		cond->depth--;
		return result;
	}

	start = cond->p;
	end = operand_end(start, OPERAND_STRING);
	if (end - start == 1 && *start == '!') {
		gboolean result;

		if (++cond->depth > COND_MAX_DEPTH) {
			cond->error = "too many '!'";
			return FALSE;
		}
		cond->p = end;
		result = !cond_primary(cond, run);
		cond->depth--;
		return result;
	}
	if (end - start == 2 && *start == '-' &&
	    strchr("nzvtrwxLhaefdspSbc", start[1]) != NULL) {
		const gchar *next = end + strspn(end, " \t\r\n");

		/* `[[ -f ]]` asks whether the string is empty */
		if (operand_end(next, OPERAND_STRING) != next) {
			cond->p = end;
			right = next_operand(cond, run, OPERAND_STRING);
			return run && bacon_cond_test_unary(cond->env, start[1], right);
		}
	}

	left = next_operand(cond, run, OPERAND_STRING);
	if (cond->error != NULL)
		return FALSE;

	/* The operator is what is written, never what a value reads. */
	if (at_operator(cond, "<") || at_operator(cond, ">")) {
		op = g_strndup(cond->p++, 1);
	} else {
		end = operand_end(cond->p, OPERAND_STRING);
		op = g_strndup(cond->p, (gsize)(end - cond->p));
		if (*op == '\0')
			return run && left[0] != '\0';
		cond->p = end;
	}

	if (strcmp(op, "=~") == 0) {
		right = next_operand(cond, run, OPERAND_REGEX);
		return run && cond->error == NULL && test_regex(cond, left, right);
	}
	if (strcmp(op, "==") == 0 || strcmp(op, "=") == 0 || strcmp(op, "!=") == 0) {
		right = next_operand(cond, run, OPERAND_PATTERN);
		return run && cond->error == NULL &&
		       (fnmatch(right, left, FNM_EXTMATCH) == 0) == (*op == '=');
	}
	if (strcmp(op, "<") == 0 || strcmp(op, ">") == 0) {
		right = next_operand(cond, run, OPERAND_STRING);
		order = strcmp(left, right);
		return run && (*op == '<' ? order < 0 : order > 0);
	}
	for (i = 0; integer_ops[i] != NULL; i++) {
		glong a;
		glong b;

		if (strcmp(op, integer_ops[i]) != 0)
			continue;
		right = next_operand(cond, run, OPERAND_STRING);
		a = strtol(left, NULL, 10);
		b = strtol(right, NULL, 10);
		return run && (i == 0 ? a == b : i == 1 ? a != b : i == 2 ? a < b :
		               i == 3 ? a <= b : i == 4 ? a > b : a >= b);
	}

	cond->error = "a binary operator is expected";
	return FALSE;
}

static gboolean
cond_and(Cond *cond, gboolean run)
{
	gboolean result = cond_primary(cond, run);

	while (cond->error == NULL && at_operator(cond, "&&")) {
		cond->p += 2;
		result = cond_primary(cond, run && result) && result;
	}
	return result;
}

static gboolean
cond_or(Cond *cond, gboolean run)
{
	gboolean result = cond_and(cond, run);

	while (cond->error == NULL && at_operator(cond, "||")) {
		cond->p += 2;
		result = cond_and(cond, run && !result) || result;
	}
	return result;
}

/*
 * bacon_cond_evaluate:
 * @parser: what expands the operands
 * @env: the variables
 * @expression: the source between "[[" and "]]"
 *
 * Returns: 0 when the expression is true, 1 when it is false and 2, with a
 *   message on stderr, when it is not one
 */
gint
bacon_cond_evaluate(BaconParser *parser, BaconEnvironment *env,
                    const gchar *expression)
{
	Cond cond = { NULL, NULL, NULL, NULL, 0 };
	gboolean result;

	cond.p = expression;
	cond.parser = parser;
	cond.env = env;
	cond.p += strspn(cond.p, " \t\r\n");
	if (*cond.p == '\0')
		return 1;

	result = cond_or(&cond, TRUE);
	cond.p += strspn(cond.p, " \t\r\n");
	if (cond.error == NULL && *cond.p != '\0')
		cond.error = "unexpected text after the expression";
	if (cond.error != NULL) {
		g_printerr("bacon: [[: %s\n", cond.error);
		return 2;
	}
	return result ? 0 : 1;
}

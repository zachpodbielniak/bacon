/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-scan.c - Extents of quotes, substitutions and words in source */

#define BACON_COMPILATION
#include "bacon-scan-private.h"

#include <string.h>

/* Every nesting level is a stack frame; no person writes this many. */
#define SCAN_MAX_DEPTH (200)

static const gchar *scan_substitution (const gchar *p, gboolean in_dquote, guint depth);

/*
 * scan_closed_quote:
 *
 * @p is on a quote.  Returns the position after the closing one, or NULL
 * when there is none.
 */
static const gchar *
scan_closed_quote(const gchar *p, guint depth)
{
	const gchar *end;

	if (*p == '\'') {
		end = strchr(p + 1, '\'');
		return end != NULL ? end + 1 : NULL;
	}

	for (p++; *p != '\0' && *p != '"';) {
		if (*p == '\\' && p[1] != '\0') {
			p += 2;
		} else if (*p == '`' || (*p == '$' && (p[1] == '(' || p[1] == '{'))) {
			p = scan_substitution(p, TRUE, depth);
			if (p == NULL)
				return NULL;
		} else {
			p++;
		}
	}
	return *p == '"' ? p + 1 : NULL;
}

/* Whether the @length bytes at @p are the reserved word @word. */
static gboolean
is_word(const gchar *p, gsize length, const gchar *word)
{
	return strlen(word) == length && strncmp(p, word, length) == 0;
}

/*
 * scan_paren:
 *
 * @p is just after the "(" of a substitution or subshell.  Returns the
 * position of the ")" that closes it, or NULL.  Quotes, comments, nested
 * substitutions and the ")" of a case pattern do not close it.
 */
static const gchar *
scan_paren(const gchar *p, guint depth)
{
	const gchar *text = p;
	guint level = 1;
	guint cases = 0;
	gboolean command = TRUE; /* the next word is where a command goes */

	if (depth > SCAN_MAX_DEPTH)
		return NULL;

	while (*p != '\0') {
		gsize length;

		if (*p == '\\' && p[1] != '\0') {
			p += 2;
			command = FALSE;
			continue;
		}
		if (*p == '$' && p[1] == '\'') {
			/* $'...' is the one single-quoted form with escapes */
			for (p += 2; *p != '\0' && *p != '\''; p++) {
				if (*p == '\\' && p[1] != '\0')
					p++;
			}
			if (*p == '\0')
				return NULL;
			p++;
			command = FALSE;
			continue;
		}
		if (*p == '\'' || *p == '"') {
			p = scan_closed_quote(p, depth + 1);
			if (p == NULL)
				return NULL;
			command = FALSE;
			continue;
		}
		if (*p == '`' || (*p == '$' && (p[1] == '(' || p[1] == '{'))) {
			p = scan_substitution(p, FALSE, depth + 1);
			if (p == NULL)
				return NULL;
			command = FALSE;
			continue;
		}
		if (g_ascii_isspace(*p) || *p == ';' || *p == '|' || *p == '&') {
			if (*p != ' ' && *p != '\t')
				command = TRUE;
			p++;
			continue;
		}
		if (*p == '#' && (p == text || g_ascii_isspace(p[-1]) ||
		                  strchr(";|&()", p[-1]) != NULL)) {
			p += strcspn(p, "\n");
			continue;
		}
		if (*p == '(') {
			if (cases == 0)
				level++;
			command = TRUE;
			p++;
			continue;
		}
		if (*p == ')') {
			if (cases == 0 && --level == 0)
				return p;
			command = cases > 0;
			p++;
			continue;
		}

		length = strcspn(p, " \t\n\r\f\v;|&()<>'\"\\$`");
		if (length == 0) {
			/* a redirection, or a dollar that starts no substitution */
			p++;
			continue;
		}
		/* A keyword glued to a quote or an expansion is not one. */
		if (p[length] != '\0' && strchr("'\"\\$`", p[length]) != NULL)
			command = FALSE;
		if (command) {
			if (is_word(p, length, "case")) {
				cases++;
				command = FALSE;
			} else if (is_word(p, length, "esac") && cases > 0) {
				cases--;
				command = FALSE;
			} else {
				command = is_word(p, length, "if") || is_word(p, length, "then") ||
				          is_word(p, length, "elif") || is_word(p, length, "else") ||
				          is_word(p, length, "while") || is_word(p, length, "until") ||
				          is_word(p, length, "do") || is_word(p, length, "time") ||
				          is_word(p, length, "{") || is_word(p, length, "!");
			}
		} else if (cases > 0 && is_word(p, length, "in")) {
			command = TRUE; /* `case x in esac` */
		}
		p += length;
	}

	return NULL;
}

/*
 * scan_substitution:
 *
 * The body of bacon_scan_substitution(), counting the nesting.
 */
static const gchar *
scan_substitution(const gchar *p, gboolean in_dquote, guint depth)
{
	if (depth > SCAN_MAX_DEPTH)
		return NULL;

	if (*p == '`') {
		for (p++; *p != '\0' && *p != '`'; p++) {
			if (*p == '\\' && p[1] != '\0')
				p++;
		}
		return *p == '`' ? p + 1 : NULL;
	}

	if (p[0] != '$')
		return NULL;

	if (p[1] == '(' && p[2] == '(') {
		guint level = 0;

		/* Arithmetic: only parentheses count, as in the evaluator. */
		for (p += 3; *p != '\0'; p++) {
			if (*p == '(')
				level++;
			else if (*p == ')' && level > 0)
				level--;
			else if (*p == ')' && p[1] == ')')
				return p + 2;
		}
		return NULL;
	}

	if (p[1] == '(') {
		p = scan_paren(p + 2, depth);
		return p != NULL ? p + 1 : NULL;
	}

	if (p[1] == '{') {
		p += 2;
		while (*p != '\0' && *p != '}') {
			if (*p == '\\' && p[1] != '\0') {
				p += 2;
				continue;
			}
			/* An apostrophe is literal in "${x:-it's}". */
			if (*p == '"' || (*p == '\'' && !in_dquote))
				p = scan_closed_quote(p, depth + 1);
			else if (*p == '`' || (*p == '$' && (p[1] == '(' || p[1] == '{')))
				p = scan_substitution(p, in_dquote, depth + 1);
			else
				p++;
			if (p == NULL)
				return NULL;
		}
		return *p == '}' ? p + 1 : NULL;
	}

	return NULL;
}

/*
 * bacon_scan_quoted:
 * @p: a position on a single or double quote
 *
 * Returns: the position after the matching quote, or the end of the text
 *   when the quote is never closed
 */
const gchar *
bacon_scan_quoted(const gchar *p)
{
	const gchar *end;

	end = scan_closed_quote(p, 0);
	if (end != NULL)
		return end;
	if (*p == '\'')
		return p + strlen(p);

	/* An unterminated substitution is plain text: look past it for the
	 * closing quote rather than giving the line up. */
	for (p++; *p != '\0' && *p != '"';) {
		end = bacon_scan_substitution(p, TRUE);
		if (end != NULL)
			p = end;
		else if (*p == '\\' && p[1] != '\0')
			p += 2;
		else
			p++;
	}
	return *p == '"' ? p + 1 : p;
}

/*
 * bacon_scan_substitution:
 * @p: a position outside single quotes
 * @in_dquote: whether @p is inside double quotes
 *
 * Returns: (nullable): the position after the $( ), $(( )), ${ } or
 *   backtick substitution starting at @p, or NULL when none starts there
 *   or it is not terminated
 */
const gchar *
bacon_scan_substitution(const gchar *p, gboolean in_dquote)
{
	if (*p != '$' && *p != '`')
		return NULL;
	return scan_substitution(p, in_dquote, 0);
}

/*
 * bacon_scan_paren:
 * @p: the position after an opening parenthesis
 *
 * Returns: (nullable): the parenthesis closing it, or NULL
 */
const gchar *
bacon_scan_paren(const gchar *p)
{
	return scan_paren(p, 0);
}

/*
 * bacon_scan_word:
 * @p: the first character of a word
 *
 * Returns: the position after the word
 */
const gchar *
bacon_scan_word(const gchar *p)
{
	while (*p != '\0' && !g_ascii_isspace(*p) && strchr(";|&()<>", *p) == NULL) {
		const gchar *end;

		if (*p == '\\' && p[1] != '\0') {
			p += 2;
			continue;
		}
		if (*p == '\'' || *p == '"') {
			p = bacon_scan_quoted(p);
			continue;
		}
		end = bacon_scan_substitution(p, FALSE);
		p = end != NULL ? end : p + 1;
	}
	return p;
}

/*
 * bacon_scan_assignment:
 * @p: the first character of a word
 *
 * Returns: (nullable): the position after the "=" when the word is
 *   NAME=value or NAME[subscript]=value, or NULL
 */
const gchar *
bacon_scan_assignment(const gchar *p)
{
	if (!g_ascii_isalpha(*p) && *p != '_')
		return NULL;
	while (g_ascii_isalnum(*p) || *p == '_')
		p++;

	if (*p == '[') {
		while (*p != '\0' && *p != ']' && !g_ascii_isspace(*p)) {
			const gchar *end = bacon_scan_substitution(p, FALSE);

			if (end != NULL)
				p = end;
			else if (*p == '\'' || *p == '"')
				p = bacon_scan_quoted(p);
			else
				p += *p == '\\' && p[1] != '\0' ? 2 : 1;
		}
		if (*p != ']')
			return NULL;
		p++;
	}

	return *p == '=' ? p + 1 : NULL;
}

/*
 * bacon_scan_subscript:
 * @p: the "[" of a subscript in which nothing is left to expand
 * @subscript: (out) (optional) (transfer full): the subscript without its
 *   quotes
 *
 * A "]" inside quotes or after a backslash belongs to the subscript: it
 * may have come from the value of a variable.
 *
 * Returns: (nullable): the position after the closing "]", or NULL when
 *   there is none and @subscript is not set
 */
const gchar *
bacon_scan_subscript(const gchar *p, gchar **subscript)
{
	GString *out = g_string_new(NULL);
	gchar quote = 0;

	for (p++; *p != '\0' && (quote != 0 || *p != ']'); p++) {
		if (quote == 0 && (*p == '\'' || *p == '"')) {
			quote = *p;
			continue;
		}
		if (*p == quote) {
			quote = 0;
			continue;
		}
		if (*p == '\\' && quote != '\'' && p[1] != '\0')
			p++;
		g_string_append_c(out, *p);
	}

	if (*p == ']' && subscript != NULL)
		*subscript = g_string_free(out, FALSE);
	else
		g_string_free(out, TRUE);
	return *p == ']' ? p + 1 : NULL;
}

/*
 * bacon_scan_quote_subscripts:
 * @text: a statement that has not been expanded
 *
 * Puts double quotes around each unquoted expansion in the subscript of an
 * assignment, `m[$k]=v`.  Nothing is split there, and without them a "]="
 * in the value ended the subscript: the rest of $k was run as a command.
 *
 * Returns: (transfer full): @text with those quotes added
 */
gchar *
bacon_scan_quote_subscripts(const gchar *text)
{
	GString *out = g_string_new(NULL);
	const gchar *copied = text;
	const gchar *p = text;

	for (;;) {
		const gchar *value;
		const gchar *end;

		p += strspn(p, " \t");
		value = bacon_scan_assignment(p);
		if (value == NULL)
			break;

		p += strcspn(p, "[=");
		while (p < value) {
			if (*p == '\'' || *p == '"') {
				p = bacon_scan_quoted(p);
				continue;
			}
			if (*p == '\\') {
				p += 2;
				continue;
			}
			end = bacon_scan_substitution(p, FALSE);
			if (end == NULL && *p == '$') {
				/* $name, or a parameter of one character */
				end = p + 1;
				if (g_ascii_isalpha(*end) || *end == '_') {
					while (g_ascii_isalnum(*end) || *end == '_')
						end++;
				} else if (*end != ']') {
					end++;
				}
			}
			if (end == NULL) {
				p++;
				continue;
			}
			g_string_append_len(out, copied, (gssize)(p - copied));
			g_string_append_printf(out, "\"%.*s\"", (gint)(end - p), p);
			p = copied = end;
		}
		if (*value == '(')
			break;
		p = bacon_scan_word(value);
	}

	g_string_append(out, copied);
	return g_string_free(out, FALSE);
}

/*
 * bacon_scan_count_assignments:
 * @text: a statement that has not been expanded
 *
 * Only a word written as an assignment is one: a value that happens to
 * read "x=1" is the name of a command.
 *
 * Returns: how many words at the start of @text are assignments
 */
guint
bacon_scan_count_assignments(const gchar *text)
{
	const gchar *p = text;
	guint count = 0;

	for (;;) {
		const gchar *value;

		while (*p == ' ' || *p == '\t')
			p++;
		value = bacon_scan_assignment(p);
		if (value == NULL)
			return count;
		count++;
		if (*value == '(')
			return count;
		p = bacon_scan_word(value);
	}
}

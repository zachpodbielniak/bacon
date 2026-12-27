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
 * bacon_scan_expansion:
 * @p: a position outside single quotes
 * @in_dquote: whether @p is inside double quotes
 *
 * Returns: (nullable): the position after the substitution, $name or
 *   parameter of one character starting at @p, or NULL
 */
const gchar *
bacon_scan_expansion(const gchar *p, gboolean in_dquote)
{
	const gchar *end = bacon_scan_substitution(p, in_dquote);

	if (end != NULL || *p != '$')
		return end;
	p++;
	if (g_ascii_isalpha(*p) || *p == '_') {
		while (g_ascii_isalnum(*p) || *p == '_')
			p++;
		return p;
	}
	return g_ascii_isdigit(*p) || (*p != '\0' && strchr("?$!#@*-", *p) != NULL) ?
	       p + 1 : NULL;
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
 * bacon_scan_index:
 * @p: the "[" of a subscript in unexpanded source
 *
 * Returns: (nullable): the position after the "]" that closes it, or NULL
 */
const gchar *
bacon_scan_index(const gchar *p)
{
	guint level = 0;

	while (*p != '\0' && *p != '\n') {
		const gchar *end = bacon_scan_substitution(p, FALSE);

		if (end != NULL) {
			p = end;
			continue;
		}
		if (*p == '\'' || *p == '"') {
			p = bacon_scan_quoted(p);
			continue;
		}
		if (*p == '[')
			level++;
		else if (*p == ']' && --level == 0)
			return p + 1;
		p += *p == '\\' && p[1] != '\0' ? 2 : 1;
	}
	return NULL;
}

/*
 * bacon_scan_assignment:
 * @p: the first character of a word
 *
 * Returns: (nullable): the position after the "=" when the word is
 *   NAME=value, NAME[subscript]=value or either with "+=", or NULL
 */
const gchar *
bacon_scan_assignment(const gchar *p)
{
	if (!g_ascii_isalpha(*p) && *p != '_')
		return NULL;
	while (g_ascii_isalnum(*p) || *p == '_')
		p++;

	if (*p == '[')
		p = bacon_scan_index(p);

	if (p != NULL && *p == '+')
		p++;
	return p != NULL && *p == '=' ? p + 1 : NULL;
}

/*
 * bacon_scan_array:
 * @p: the "(" of an array in unexpanded source
 *
 * What is in it are words, over as many lines as it takes: "if" and "case"
 * are two of them, and a comment may stand between.
 *
 * Returns: (nullable): the position after the ")" that ends it, or NULL
 */
const gchar *
bacon_scan_array(const gchar *p)
{
	for (p++;;) {
		const gchar *end;

		p += strspn(p, " \t\r\n");
		if (*p == '\0')
			return NULL;
		if (*p == ')')
			return p + 1;
		if (*p == '#') {
			p += strcspn(p, "\n");
			continue;
		}
		end = bacon_scan_word(p);
		p = end > p ? end : p + 1;
	}
}

/*
 * bacon_scan_flatten_arrays:
 * @text: a statement that has not been expanded
 *
 * An array's words may be on lines of their own with comments behind them.
 * Those go before anything is expanded: "# it's" is no quote.
 *
 * Returns: (transfer full): @text with every array in it on one line
 */
gchar *
bacon_scan_flatten_arrays(const gchar *text)
{
	GString *out = g_string_new(NULL);
	const gchar *p = text;

	while (*p != '\0') {
		const gchar *value = bacon_scan_assignment(p);
		const gchar *end;

		if (value == NULL || *value != '(' || bacon_scan_array(value) == NULL) {
			end = bacon_scan_word(p);
			if (end == p)
				end++;
			g_string_append_len(out, p, (gssize)(end - p));
			p = end;
			continue;
		}
		g_string_append_len(out, p, (gssize)(value + 1 - p));
		for (p = value + 1; *p != ')';) {
			p += strspn(p, " \t\r\n");
			if (*p == '#') {
				p += strcspn(p, "\n");
				continue;
			}
			if (*p == ')')
				break;
			end = bacon_scan_word(p);
			if (end == p)
				end++;
			if (out->str[out->len - 1] != '(')
				g_string_append_c(out, ' ');
			g_string_append_len(out, p, (gssize)(end - p));
			p = end;
		}
	}
	return g_string_free(out, FALSE);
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
			end = bacon_scan_expansion(p, FALSE);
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

/* Whether the word at @p is @word, unquoted and whole. */
static gboolean
at_word(const gchar *p, const gchar *word)
{
	gsize length = strlen(word);

	return strncmp(p, word, length) == 0 &&
	       (p[length] == '\0' || g_ascii_isspace(p[length]) ||
	        strchr(";|&()<>", p[length]) != NULL);
}

/* The position of the next thing that is not a blank, a newline, a
 * line joined to the next or a comment; @p starts a word. */
static const gchar *
skip_space(const gchar *p)
{
	for (;;) {
		p += strspn(p, " \t\r\n");
		if (*p == '\\' && p[1] == '\n')
			p += 2;
		else if (*p == '#')
			p += strcspn(p, "\n");
		else
			return p;
	}
}

static const gchar *scan_compound (const gchar *p, gboolean *open, guint depth);

/* What ends a list besides the words asked for. */
typedef enum {
	LIST_WHOLE,     /* nothing */
	LIST_STATEMENT, /* the operator after the first statement */
	LIST_PART       /* that, or the pipe after the first command */
} ListExtent;

/*
 * scan_list:
 * @p: where a command may start
 * @words: (nullable): what ends the list: reserved words, which count only
 *   where a command may start, ")" and ";;"
 * @extent: what else ends it
 * @open: (out): set when a compound command in the list is not closed
 *
 * A compound command is stepped over whole, so a word or an operator of
 * one nested in the list is not taken for the list's own.
 *
 * Returns: (nullable): the position of what ended the list, the end of the
 *   text for one that is only a statement, or NULL
 */
static const gchar *
scan_list(
	const gchar *p,
	const gchar *const *words,
	ListExtent extent,
	gboolean *open,
	guint depth
){
	gboolean command = TRUE; /* a command may start here */
	gboolean joined = FALSE; /* what follows a newline belongs to this */
	gboolean word = TRUE;    /* a word starts here */

	if (depth > SCAN_MAX_DEPTH) {
		*open = TRUE;
		return NULL;
	}

	while (*p != '\0') {
		const gchar *end;
		guint i;

		if (*p == ' ' || *p == '\t' || *p == '\r') {
			p++;
			word = TRUE;
			continue;
		}
		if (*p == '\\' && p[1] == '\n') {
			p += 2;
			continue;
		}
		if (*p == '#' && word) {
			p += strcspn(p, "\n");
			continue;
		}
		if (*p == '\n') {
			if (extent != LIST_WHOLE && !joined)
				return p;
			p++;
			command = word = TRUE;
			continue;
		}

		/* The operators between commands. */
		if (*p == ';' && (p[1] == ';' || p[1] == '&')) {
			for (i = 0; words != NULL && words[i] != NULL; i++) {
				if (strcmp(words[i], ";;") == 0)
					return p;
			}
			p += p[1] == ';' && p[2] == '&' ? 3 : 2;
			command = word = TRUE;
			continue;
		}
		if (*p == ';' || (*p == '&' && p[1] == '&') || (*p == '|' && p[1] == '|')) {
			if (extent != LIST_WHOLE)
				return p;
			p += *p == ';' ? 1 : 2;
			command = word = TRUE;
			continue;
		}
		if (*p == '|') {
			if (extent == LIST_PART)
				return p;
			p += p[1] == '&' ? 2 : 1;
			command = joined = word = TRUE;
			continue;
		}
		if (*p == '<' || *p == '>' || (*p == '&' && p[1] == '>')) {
			p += strspn(p, "<>&");
			if (*p == '|' && p[-1] == '>')
				p++; /* ">|" is no pipe */
			command = joined = FALSE;
			word = TRUE;
			continue;
		}
		if (*p == '&') {
			if (extent != LIST_WHOLE)
				return p;
			p++;
			command = word = TRUE;
			joined = FALSE;
			continue;
		}

		if (command && word) {
			static const gchar *const leads[] = {
				"!", "time", "then", "do", "else", "elif", NULL
			};

			for (i = 0; words != NULL && words[i] != NULL; i++) {
				if (at_word(p, words[i]))
					return p;
			}
			for (i = 0; leads[i] != NULL; i++) {
				if (at_word(p, leads[i]))
					break;
			}
			if (leads[i] != NULL) {
				p += strlen(leads[i]);
				joined = FALSE;
				continue;
			}
			if (at_word(p, "coproc")) {
				/* a name may stand before the compound command */
				const gchar *name = skip_space(p + strlen("coproc"));

				p = name;
				end = skip_space(name + strspn(name, G_CSET_A_2_Z G_CSET_a_2_z
				                               G_CSET_DIGITS "_"));
				if (scan_compound(name, open, depth + 1) == NULL &&
				    scan_compound(end, open, depth + 1) != NULL)
					p = end;
				*open = FALSE;
				joined = FALSE;
				if (*p != '\0')
					continue;
			}
			end = scan_compound(p, open, depth + 1);
			if (*open)
				return NULL;
			if (end != NULL) {
				p = end;
				joined = FALSE;
				word = TRUE;
				continue;
			}
		}

		if (*p == ')') {
			for (i = 0; words != NULL && words[i] != NULL; i++) {
				if (strcmp(words[i], ")") == 0)
					return p;
			}
			p++;
			command = word = TRUE;
			continue;
		}

		/* An array's words may read "if" or "case". */
		if (word && (end = bacon_scan_assignment(p)) != NULL && *end == '(') {
			end = bacon_scan_array(end);
			p = end != NULL ? end : p + strlen(p);
			command = joined = word = FALSE;
			continue;
		}

		command = joined = word = FALSE;
		if (*p == '\\' && p[1] != '\0')
			p += 2;
		else if (*p == '\'' || *p == '"')
			p = bacon_scan_quoted(p);
		else if ((end = bacon_scan_substitution(p, FALSE)) != NULL)
			p = end;
		else if (*p == '(' && (end = scan_paren(p + 1, depth)) != NULL)
			p = end + 1; /* an array, or a pattern */
		else if (*p == '{' && (end = bacon_scan_brace(p + 1)) != NULL)
			p = end + 1; /* C given to a command, or a list to expand */
		else
			p++;
	}

	return extent != LIST_WHOLE ? p : NULL;
}

/* The position after the case command whose keyword is at @p. */
static const gchar *
scan_case(const gchar *p, gboolean *open, guint depth)
{
	static const gchar *const ends[] = { ";;", "esac", NULL };

	*open = TRUE;
	p = skip_space(p + strlen("case"));
	p = skip_space(bacon_scan_word(p));
	if (!at_word(p, "in"))
		return NULL;

	for (p = skip_space(p + strlen("in")); !at_word(p, "esac"); p = skip_space(p)) {
		p = bacon_scan_pattern(p);
		if (p == NULL)
			return NULL;
		*open = FALSE;
		p = scan_list(p + 1, ends, LIST_WHOLE, open, depth);
		*open = TRUE;
		if (p == NULL)
			return NULL;
		if (*p == ';')
			p += p[1] == ';' && p[2] == '&' ? 3 : 2;
	}
	*open = FALSE;
	return p + strlen("esac");
}

/*
 * scan_compound:
 *
 * The body of bacon_scan_compound(), counting the nesting.
 */
static const gchar *
scan_compound(const gchar *p, gboolean *open, guint depth)
{
	static const struct {
		const gchar *open;
		const gchar *close[2];
	} kinds[] = {
		{ "if",     { "fi", NULL } },
		{ "for",    { "done", NULL } },
		{ "while",  { "done", NULL } },
		{ "until",  { "done", NULL } },
		{ "select", { "done", NULL } },
		{ "{",      { "}", NULL } }
	};
	static const gchar *const paren[] = { ")", NULL };
	const gchar *end;
	guint i;

	*open = FALSE;
	for (i = 0; i < G_N_ELEMENTS(kinds); i++) {
		if (!at_word(p, kinds[i].open))
			continue;
		/* `ls --structured | select name size` picks columns; only with a
		 * name and "in" is it the loop. */
		if (strcmp(kinds[i].open, "select") == 0 &&
		    !at_word(skip_space(bacon_scan_word(skip_space(p + strlen("select")))), "in"))
			return NULL;
		p = scan_list(p + strlen(kinds[i].open), kinds[i].close, LIST_WHOLE,
		              open, depth);
		*open = p == NULL;
		return p != NULL ? p + strlen(kinds[i].close[0]) : NULL;
	}
	if (at_word(p, "case"))
		return scan_case(p, open, depth);

	if (p[0] == '[' && p[1] == '[' && g_ascii_isspace(p[2])) {
		end = bacon_scan_test(p + 2);
		*open = end == NULL;
		return end != NULL ? end + 2 : NULL;
	}

	if (p[0] == '(' && p[1] == '(') {
		guint level = 0;

		for (end = p + 2; *end != '\0'; end++) {
			if (*end == '(')
				level++;
			else if (*end == ')' && level > 0)
				level--;
			else if (*end == ')' && end[1] == ')')
				return end + 2;
		}
	}
	if (*p == '(') {
		end = scan_list(p + 1, paren, LIST_WHOLE, open, depth);
		*open = end == NULL;
		return end != NULL ? end + 1 : NULL;
	}

	/* A function: name() { ... }, function name { ... } */
	{
		gboolean keyword = at_word(p, "function");

		if (keyword)
			p = skip_space(p + strlen("function"));
		end = p + strspn(p, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "_-.:");
		if (end == p)
			return NULL;
		p = end + strspn(end, " \t");
		if (*p == '(' && p[1 + strspn(p + 1, " \t")] == ')')
			p = strchr(p, ')') + 1;
		else if (!keyword)
			return NULL;
		p = skip_space(p);
		if (*p == '\0') {
			*open = TRUE;
			return NULL;
		}
		return *p == '{' || *p == '(' ? scan_compound(p, open, depth + 1) : NULL;
	}
}

/*
 * bacon_scan_compound:
 * @p: where a command starts
 * @open: (out) (optional): whether one starts there and is not closed
 *
 * Returns: (nullable): the position after the compound command or function
 *   definition starting at @p, or NULL
 */
const gchar *
bacon_scan_compound(const gchar *p, gboolean *open)
{
	gboolean unclosed;
	const gchar *end = scan_compound(p, &unclosed, 0);

	if (open != NULL)
		*open = unclosed;
	return end;
}

/*
 * bacon_scan_statement:
 * @p: where a statement starts
 * @open: (out): whether a compound command in it is not closed
 *
 * Returns: the position of the ";", "&", "&&", "||" or newline that ends
 *   the statement, or the end of the text
 */
const gchar *
bacon_scan_statement(const gchar *p, gboolean *open)
{
	const gchar *end;

	*open = FALSE;
	end = scan_list(p, NULL, LIST_STATEMENT, open, 0);
	return end != NULL ? end : p + strlen(p);
}

/*
 * bacon_scan_part:
 * @p: where a part of a pipeline starts
 * @open: (out): whether a compound command in it is not closed
 *
 * Returns: the position of the "|" or of the operator that ends the part,
 *   or the end of the text
 */
const gchar *
bacon_scan_part(const gchar *p, gboolean *open)
{
	const gchar *end;

	*open = FALSE;
	end = scan_list(p, NULL, LIST_PART, open, 0);
	return end != NULL ? end : p + strlen(p);
}

/*
 * bacon_scan_until:
 * @p: where a command may start
 * @words: what to look for, as for a list
 *
 * Returns: (nullable): the position of the first of @words that belongs to
 *   the list starting at @p and not to a command nested in it, or NULL
 */
const gchar *
bacon_scan_until(const gchar *p, const gchar *const *words)
{
	gboolean open = FALSE;

	return scan_list(p, words, LIST_WHOLE, &open, 0);
}

/*
 * bacon_scan_pattern:
 * @p: the start of a pattern of a case command, or the "(" before it
 *
 * Returns: (nullable): the ")" that ends the pattern, or NULL
 */
const gchar *
bacon_scan_pattern(const gchar *p)
{
	guint level = 0;

	if (*p == '(')
		p++;
	while (*p != '\0') {
		const gchar *end = bacon_scan_substitution(p, FALSE);

		if (end != NULL)
			p = end;
		else if (*p == '\'' || *p == '"')
			p = bacon_scan_quoted(p);
		else if (*p == '\\' && p[1] != '\0')
			p += 2;
		else if (*p == ')' && level == 0)
			return p;
		else {
			if (*p == '(')
				level++;
			else if (*p == ')')
				level--;
			p++;
		}
	}
	return NULL;
}

/*
 * bacon_scan_brace:
 * @p: the position after an opening brace
 *
 * Returns: (nullable): the brace closing it, or NULL
 */
const gchar *
bacon_scan_brace(const gchar *p)
{
	guint level = 0;

	while (*p != '\0') {
		const gchar *end = bacon_scan_substitution(p, FALSE);

		if (end != NULL) {
			p = end;
			continue;
		}
		if (*p == '\'' || *p == '"') {
			p = bacon_scan_quoted(p);
			continue;
		}
		if (*p == '{')
			level++;
		else if (*p == '}' && level-- == 0)
			return p;
		p++;
	}
	return NULL;
}

/*
 * bacon_scan_test:
 * @p: the position after the "[[" of an extended test
 *
 * Only a word of its own closes the test: in "[[:space:]]" and in quotes
 * the brackets belong to an operand.
 *
 * Returns: (nullable): the "]]" that closes it, or NULL
 */
const gchar *
bacon_scan_test(const gchar *p)
{
	gboolean word = TRUE;

	while (*p != '\0') {
		const gchar *end;

		if (word && at_word(p, "]]"))
			return p;
		word = g_ascii_isspace(*p);
		end = bacon_scan_substitution(p, FALSE);
		if (end != NULL)
			p = end;
		else if (*p == '\'' || *p == '"')
			p = bacon_scan_quoted(p);
		else
			p += *p == '\\' && p[1] != '\0' ? 2 : 1;
	}
	return NULL;
}

/* The text of a word without its quotes; @quoted says whether it had any. */
static gchar *
unquote_word(const gchar *p, const gchar *end, gboolean *quoted)
{
	GString *out = g_string_new(NULL);
	gchar quote = 0;

	*quoted = FALSE;
	for (; p < end; p++) {
		if (quote == 0 && *p == '$' && p + 1 < end && (p[1] == '\'' || p[1] == '"')) {
			continue; /* $'...' and $"..." */
		} else if (*p == quote) {
			quote = 0;
		} else if (quote == 0 && (*p == '\'' || *p == '"')) {
			quote = *p;
			*quoted = TRUE;
		} else if (*p == '\\' && quote != '\'' && p + 1 < end &&
		           (quote == 0 || strchr("\\\"$`", p[1]) != NULL)) {
			g_string_append_c(out, *++p);
			*quoted = TRUE;
		} else {
			g_string_append_c(out, *p);
		}
	}
	return g_string_free(out, FALSE);
}

/* A substitution or a quote that is not closed goes on to the end. */
#define END_OR(found, end) ((found) != NULL && (found) <= (end) ? (found) : (end))

/*
 * scan_heredocs:
 * @p: source outside quotes, or inside double quotes with @dquote
 * @end: where that source stops
 *
 * Adds the here-document operators between @p and @end to @found.  What is
 * not closed goes on to @end: a here-document starts on a line, and the
 * "$(" or the quote it is in may well end on a later one.  @open gets what
 * was not.
 */
typedef enum {
	OPEN_SUBSTITUTION = 1 << 0, /* a "$(" */
	OPEN_QUOTE        = 1 << 1  /* or `...` or ${ }: blanks count in it */
} OpenFlags;

static void
scan_heredocs(
	const gchar *p,
	const gchar *end,
	gboolean dquote,
	gboolean backtick,
	GArray *found,
	guint *open,
	guint depth
){
	gboolean word = TRUE; /* a word starts here */

	if (depth > SCAN_MAX_DEPTH)
		return;

	while (p < end) {
		const gchar *close;

		if (*p == '\\' && p + 1 < end) {
			p += 2;
			word = FALSE;
			continue;
		}
		if (*p == '`' || (*p == '$' && p[1] == '(' && p[2] != '(')) {
			gsize lead = *p == '`' ? 1 : 2;

			close = scan_substitution(p, dquote, depth);
			if (close == NULL)
				*open |= lead == 2 ? OPEN_SUBSTITUTION : OPEN_QUOTE;
			/* the closing "`" is not one that opens another */
			if (p + lead < END_OR(close, end))
				scan_heredocs(p + lead, close != NULL && close <= end && lead == 1 ?
				              close - 1 : END_OR(close, end), FALSE,
				              backtick || lead == 1, found, open, depth + 1);
			close = END_OR(close, end);
			p = close;
			word = FALSE;
			continue;
		}
		/* "<<" shifts in $(( )), and is text in ${ }. */
		if (*p == '$' && (p[1] == '(' || p[1] == '{')) {
			close = scan_substitution(p, dquote, depth);
			if (close == NULL)
				*open |= p[1] == '(' ? OPEN_SUBSTITUTION : OPEN_QUOTE;
			p = END_OR(close, end);
			word = FALSE;
			continue;
		}
		if (dquote) {
			p++;
			continue;
		}
		if (*p == '$' && p[1] == '\'') {
			for (p += 2; p < end && *p != '\''; p++) {
				if (*p == '\\')
					p++;
			}
			if (p >= end)
				*open |= OPEN_QUOTE;
			p++;
			word = FALSE;
			continue;
		}
		if (*p == '\'' || *p == '"') {
			close = scan_closed_quote(p, depth);
			if (close == NULL)
				*open |= OPEN_QUOTE;
			close = END_OR(close, end);
			if (*p == '"')
				scan_heredocs(p + 1, close, TRUE, backtick, found, open, depth + 1);
			p = close;
			word = FALSE;
			continue;
		}
		if (*p == '#' && word) {
			close = strchr(p, '\n');
			p = END_OR(close, end);
			continue;
		}
		if (*p == '(' && p[1] == '(' && word) {
			guint level = 0;

			/* (( )) is arithmetic, as in scan_compound() */
			for (p++; p < end; p++) {
				if (*p == '(')
					level++;
				else if (*p == ')' && --level == 0)
					break;
			}
			p += p < end;
			continue;
		}
		if (word && (g_ascii_isalpha(*p) || *p == '_')) {
			close = p + strspn(p, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "_");
			if (*close == '[' && (close = bacon_scan_index(close)) != NULL &&
			    close < end && (*close == '=' || (*close == '+' && close[1] == '='))) {
				p = close; /* a[1<<2]=x */
				word = FALSE;
				continue;
			}
			/* f(1 << 2) is a call in C; a function's "()" is empty. */
			close = p + strspn(p, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "_");
			if (*close == '(' && close[1 + strspn(close + 1, " \t")] != ')') {
				p = END_OR(scan_paren(close + 1, depth), end);
				word = FALSE;
				continue;
			}
		}
		if (*p == '<' && p[1] == '<') {
			BaconHeredoc doc = { NULL, NULL, NULL, FALSE, FALSE, FALSE };

			if (p[2] == '<') {
				p += 3;
				word = TRUE;
				continue;
			}
			doc.start = p;
			doc.strip_tabs = p[2] == '-';
			p += doc.strip_tabs ? 3 : 2;
			p += strspn(p, " \t");
			close = MIN(bacon_scan_word(p), end);
			if (close > p) {
				doc.end = close;
				doc.delimiter = unquote_word(p, close, &doc.literal);
				doc.backtick = backtick;
				g_array_append_val(found, doc);
			}
			p = MAX(p, close);
			word = FALSE;
			continue;
		}
		word = g_ascii_isspace(*p) || strchr(";|&()<>", *p) != NULL;
		p++;
	}
}

static void
clear_heredoc(gpointer data)
{
	g_free(((BaconHeredoc *)data)->delimiter);
}

/*
 * bacon_scan_heredocs:
 * @text: source up to the end of a line
 *
 * Returns: (transfer full): a #GArray of #BaconHeredoc, the operators of
 *   here-documents in @text in the order their bodies follow
 */
GArray *
bacon_scan_heredocs(const gchar *text)
{
	GArray *found = g_array_new(FALSE, FALSE, sizeof(BaconHeredoc));
	guint open = 0;

	g_array_set_clear_func(found, clear_heredoc);
	scan_heredocs(text, text + strlen(text), FALSE, FALSE, found, &open, 0);
	return found;
}

/* The OpenFlags of what is not closed in @text. */
static guint
scan_open(const gchar *text)
{
	g_autoptr(GArray) found = NULL;
	guint open = 0;

	found = g_array_new(FALSE, FALSE, sizeof(BaconHeredoc));
	g_array_set_clear_func(found, clear_heredoc);
	scan_heredocs(text, text + strlen(text), FALSE, FALSE, found, &open, 0);
	return open;
}

/* Whether a "$(" in @text, in double quotes or not, is not closed. */
gboolean
bacon_scan_is_open(const gchar *text)
{
	return strstr(text, "$(") != NULL && (scan_open(text) & OPEN_SUBSTITUTION) != 0;
}

/* Whether @text ends inside quotes, where the next line's blanks count. */
gboolean
bacon_scan_in_quote(const gchar *text)
{
	return strpbrk(text, "'\"`{") != NULL && (scan_open(text) & OPEN_QUOTE) != 0;
}

/*
 * bacon_scan_goes_on:
 * @text: whole lines of shell source, without the last newline
 *
 * Returns: whether the command in @text goes on in the next line for another
 *   reason than a compound command or a "$(" that is open: a quote or an
 *   array that is, an operator with nothing after it, or a "\"
 */
gboolean
bacon_scan_goes_on(const gchar *text)
{
	const gchar *p = text;
	gboolean waiting = FALSE; /* for the command after a |, && or || */

	if (bacon_scan_in_quote(text))
		return TRUE;

	while (*p != '\0') {
		const gchar *value;
		const gchar *end;

		if (g_ascii_isspace(*p)) {
			p++;
			continue;
		}
		if (*p == '\\' && (p[1] == '\0' || p[1] == '\n')) {
			if (p[1] == '\0')
				return TRUE;
			p += 2;
			continue;
		}
		if (*p == '#') {
			p += strcspn(p, "\n");
			continue;
		}
		if (*p == '|' || (*p == '&' && p[1] == '&')) {
			waiting = TRUE;
			p += p[1] == '|' || p[1] == '&' ? 2 : 1;
			continue;
		}
		waiting = FALSE;
		if (*p == '>' && (p[1] == '|' || p[1] == '&')) {
			p += 2;
			continue;
		}
		value = bacon_scan_assignment(p);
		if (value != NULL && *value == '(') {
			p = bacon_scan_array(value);
			if (p == NULL)
				return TRUE;
			continue;
		}
		end = bacon_scan_word(p);
		p = end > p ? end : p + 1;
		/* The "\" may be the last thing of a word too, but not of '\'. */
		if (*p == '\0' && end[-1] == '\\') {
			const gchar *start = end;

			while (start > text && start[-1] == '\\')
				start--;
			return (end - start) % 2 == 1;
		}
	}
	return waiting;
}

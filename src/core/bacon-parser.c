/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-parser.c - Shell command parser implementation */

#define BACON_COMPILATION
#include "bacon-parser.h"
#include "bacon-scan-private.h"
#include "bacon-shell.h"
#include "bacon-shell-private.h"
#include "bacon-child-private.h"
#include "bacon-cond-private.h"
#include "bacon-pipeline.h"
#include "bacon-pipeline-stage.h"
#include "bacon-environment.h"
#include "bacon-history.h"
#include "bacon-glob.h"
#include "../boxed/bacon-token.h"
#include "../boxed/bacon-redirection.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdio.h>
#include <fnmatch.h>
#include <locale.h>

/**
 * SECTION:bacon-parser
 * @title: BaconParser
 * @short_description: Tokenizer and parser for shell commands
 *
 * #BaconParser converts raw command-line text into structured
 * #BaconPipeline objects.  It handles quoting, escaping, variable
 * expansion, glob expansion, tilde expansion, and command
 * substitution.
 */

typedef struct _BaconParserPrivate BaconParserPrivate;

struct _BaconParserPrivate
{
    BaconShell *shell;  /* weak reference */
};

struct _BaconParser
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconParser, bacon_parser, G_TYPE_OBJECT)

static void
on_shell_weak_notify(gpointer data, GObject *where_the_object_was)
{
    BaconParserPrivate *priv;

    priv = bacon_parser_get_instance_private(BACON_PARSER(data));
    priv->shell = NULL;
    (void)where_the_object_was;
}

static void
bacon_parser_dispose(GObject *object)
{
    BaconParserPrivate *priv;

    priv = bacon_parser_get_instance_private(BACON_PARSER(object));

    if (priv->shell != NULL) {
        g_object_weak_unref(G_OBJECT(priv->shell),
                             on_shell_weak_notify, object);
        priv->shell = NULL;
    }

    G_OBJECT_CLASS(bacon_parser_parent_class)->dispose(object);
}

static void
bacon_parser_class_init(BaconParserClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = bacon_parser_dispose;
}

static void
bacon_parser_init(BaconParser *self)
{
    BaconParserPrivate *priv;

    priv = bacon_parser_get_instance_private(self);
    priv->shell = NULL;
}

BaconParser *
bacon_parser_new(BaconShell *shell)
{
    BaconParser *self;
    BaconParserPrivate *priv;

    self = g_object_new(BACON_TYPE_PARSER, NULL);
    priv = bacon_parser_get_instance_private(self);

    if (shell != NULL) {
        priv->shell = shell;
        g_object_weak_ref(G_OBJECT(shell), on_shell_weak_notify, self);
    }

    return self;
}

/* ---- Tokenizer ---- */

/**
 * is_operator_start:
 * @c: a character
 *
 * Returns %TRUE if @c can begin a shell operator token.
 */
static gboolean
is_operator_start(char c)
{
    return (c == '|' || c == '&' || c == ';' ||
            c == '>' || c == '<' || c == '(' || c == ')');
}

/**
 * read_single_quoted:
 * @p: pointer into the input (positioned after the opening ')
 * @end: end of input
 * @out: GString to append characters to
 * @closed: (out): whether the closing quote was found
 *
 * Reads characters until a closing single quote is found.
 * Returns the pointer past the closing quote, or @end on error.
 */
static const gchar *
read_single_quoted(const gchar *p, const gchar *end, GString *out, gboolean *closed)
{
    while (p < end && *p != '\'') {
        g_string_append_c(out, *p);
        p++;
    }
	*closed = p < end;
	if (*closed)
        p++;  /* skip closing quote */
    return p;
}

/**
 * read_ansi_c_quoted:
 * @p: pointer into the input (positioned after the $' opening)
 * @end: end of input
 * @out: GString to append characters to
 * @closed: (out): whether the closing quote was found
 *
 * Reads a $'...' ANSI-C quoted string, interpreting escape sequences:
 *   \\ \a \b \e \f \n \r \t \v \' \" \0nnn \xHH
 * Returns the pointer past the closing quote, or @end on error.
 */
static const gchar *
read_ansi_c_quoted(const gchar *p, const gchar *end, GString *out, gboolean *closed)
{
	while (p < end && *p != '\'') {
		if (*p == '\\' && (p + 1) < end) {
			p++;
			switch (*p) {
			case '\\': g_string_append_c(out, '\\'); break;
			case 'a':  g_string_append_c(out, '\a'); break;
			case 'b':  g_string_append_c(out, '\b'); break;
			case 'e':  g_string_append_c(out, '\033'); break;
			case 'f':  g_string_append_c(out, '\f'); break;
			case 'n':  g_string_append_c(out, '\n'); break;
			case 'r':  g_string_append_c(out, '\r'); break;
			case 't':  g_string_append_c(out, '\t'); break;
			case 'v':  g_string_append_c(out, '\v'); break;
			case '\'': g_string_append_c(out, '\''); break;
			case '"':  g_string_append_c(out, '"'); break;
			case '0': {
				guint val = 0;
				gint i;

				for (i = 0; i < 3 && (p + 1) < end &&
				     *(p + 1) >= '0' && *(p + 1) <= '7'; i++) {
					p++;
					val = val * 8 + (guint)(*p - '0');
				}
				g_string_append_c(out, (gchar)(val & 0xFF));
				break;
			}
			case 'x': {
				guint val = 0;
				gint i;

				for (i = 0; i < 2 && (p + 1) < end &&
				     g_ascii_isxdigit(*(p + 1)); i++) {
					p++;
					val = val * 16 +
					      (guint)g_ascii_xdigit_value(*p);
				}
				g_string_append_c(out, (gchar)(val & 0xFF));
				break;
			}
			default:
				g_string_append_c(out, '\\');
				g_string_append_c(out, *p);
				break;
			}
			p++;
		} else {
			g_string_append_c(out, *p);
			p++;
		}
	}
	*closed = p < end;
	if (*closed)
		p++;  /* skip closing quote */
	return p;
}

/*
 * bacon_parser_decode_ansi_c:
 * @text: source that has not been expanded
 *
 * Writes each $'...' as the same text in '...'.  A word is read in several
 * places, and an assignment was one that did not know the form: `x=$'a\tb'`
 * was the text `$a\tb`.  Done first, no reader after it has to know it.
 *
 * Returns: (nullable) (transfer full): the text, or NULL when it has none
 */
gchar *
bacon_parser_decode_ansi_c(const gchar *text)
{
	GString *out;
	const gchar *end = text + strlen(text);
	const gchar *p = text;

	if (strstr(text, "$'") == NULL)
		return NULL;

	out = g_string_sized_new((gsize)(end - text));
	while (*p != '\0') {
		const gchar *next;

		if (*p == '$' && p[1] == '\'') {
			g_autoptr(GString) value = g_string_new(NULL);
			gboolean closed;
			const gchar *c;

			next = read_ansi_c_quoted(p + 2, end, value, &closed);
			if (closed) {
				g_string_append_c(out, '\'');
				for (c = value->str; *c != '\0'; c++) {
					if (*c == '\'')
						g_string_append(out, "'\\''");
					else
						g_string_append_c(out, *c);
				}
				g_string_append_c(out, '\'');
				p = next;
				continue;
			}
		}
		/* What is quoted, and the source of a substitution, stays. */
		next = bacon_scan_substitution(p, FALSE);
		if (next == NULL && (*p == '\'' || *p == '"'))
			next = bacon_scan_quoted(p);
		else if (next == NULL && *p == '\\' && p[1] != '\0')
			next = p + 2;
		else if (next == NULL && *p == '#' &&
		         (p == text || strchr(" \t\n;|&()<>", p[-1]) != NULL))
			next = p + strcspn(p, "\n");
		if (next == NULL)
			next = p + 1;
		g_string_append_len(out, p, (gssize)(next - p));
		p = next;
	}
	return g_string_free(out, FALSE);
}

/**
 * read_double_quoted:
 * @p: pointer into the input (positioned after the opening ")
 * @end: end of input
 * @out: GString to append characters to
 * @closed: (out): whether the closing quote was found
 *
 * Reads characters until a closing double quote, handling backslash
 * escapes for $, `, \, ", and newline.
 */
static const gchar *
read_double_quoted(const gchar *p, const gchar *end, GString *out, gboolean *closed)
{
    while (p < end && *p != '"') {
        if (*p == '\\' && (p + 1) < end) {
            char next;

            next = *(p + 1);
            if (next == '$' || next == '`' || next == '"' ||
                next == '\\' || next == '\n') {
                if (next != '\n')
                    g_string_append_c(out, next);
                p += 2;
                continue;
            }
        }
        g_string_append_c(out, *p);
        p++;
    }
	*closed = p < end;
	if (*closed)
        p++;  /* skip closing quote */
    return p;
}

GPtrArray *
bacon_parser_tokenize(BaconParser  *self,
                      const gchar *text)
{
    GPtrArray *tokens;
    const gchar *p;
    const gchar *end;
    guint line;
    guint col;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    tokens = g_ptr_array_new_with_free_func((GDestroyNotify)bacon_token_free);
    p = text;
    end = text + strlen(text);
    line = 1;
    col = 1;

    while (p < end) {
		/* A comment starts only at a token boundary. Hashes inside a
		 * word or quotes remain literal; do not consume the newline. */
		if (*p == '#') {
			while (p < end && *p != '\n') {
				p++;
				col++;
			}
			continue;
		}
        /* Skip whitespace */
        if (*p == ' ' || *p == '\t') {
            p++;
            col++;
            continue;
        }

        /* Newline */
        if (*p == '\n') {
            g_ptr_array_add(tokens,
                             bacon_token_new(BACON_TOKEN_NEWLINE, "\n",
                                            line, col, 1));
            p++;
            line++;
            col = 1;
            continue;
        }

        /* Operators */
        if (*p == '|') {
            if ((p + 1) < end && *(p + 1) == '|') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_OR, "||",
                                                line, col, 2));
                p += 2;
                col += 2;
            } else if ((p + 1) < end && *(p + 1) == '&') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_PIPE_STDERR,
                                                "|&", line, col, 2));
                p += 2;
                col += 2;
            } else {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_PIPE, "|",
                                                line, col, 1));
                p++;
                col++;
            }
            continue;
        }

        if (*p == '&') {
            if ((p + 1) < end && *(p + 1) == '&') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_AND, "&&",
                                                line, col, 2));
                p += 2;
                col += 2;
            } else if ((p + 1) < end && *(p + 1) == '>') {
                if ((p + 2) < end && *(p + 2) == '>') {
                    g_ptr_array_add(tokens,
                        bacon_token_new(BACON_TOKEN_REDIRECT_BOTH_APPEND,
                                        "&>>", line, col, 3));
                    p += 3;
                    col += 3;
                } else {
                    g_ptr_array_add(tokens,
                        bacon_token_new(BACON_TOKEN_REDIRECT_BOTH,
                                        "&>", line, col, 2));
                    p += 2;
                    col += 2;
                }
            } else {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_AMPERSAND, "&",
                                                line, col, 1));
                p++;
                col++;
            }
            continue;
        }

        if (*p == ';') {
            g_ptr_array_add(tokens,
                             bacon_token_new(BACON_TOKEN_SEMICOLON, ";",
                                            line, col, 1));
            p++;
            col++;
            continue;
        }

        if (*p == '(') {
            g_ptr_array_add(tokens,
                             bacon_token_new(BACON_TOKEN_LPAREN, "(",
                                            line, col, 1));
            p++;
            col++;
            continue;
        }

        if (*p == ')') {
            g_ptr_array_add(tokens,
                             bacon_token_new(BACON_TOKEN_RPAREN, ")",
                                            line, col, 1));
            p++;
            col++;
            continue;
        }

		/* IO numbers are special only at the start of an unquoted
		 * token, immediately adjacent to < or >. Preserve the number
		 * in the operator so the parser can choose the source fd. */
		{
			const gchar *op = p;

			while (op < end && g_ascii_isdigit(*op))
				op++;
			if (op < end && (*op == '<' || *op == '>')) {
				const gchar *start = p;
				gchar direction = *op;
				BaconTokenType type;
				gboolean duplicate = FALSE;
				g_autofree gchar *operator_text = NULL;

				type = direction == '<' ? BACON_TOKEN_REDIRECT_IN : BACON_TOKEN_REDIRECT_OUT;
				p = op + 1;
				if (p < end && *p == direction) {
                    p++;
					type = direction == '<' ? BACON_TOKEN_HEREDOC : BACON_TOKEN_REDIRECT_APPEND;
					if (direction == '<' && p < end && *p == '<') {
						p++;
						type = BACON_TOKEN_HERESTRING;
					}
				} else if (direction == '>' && p < end && *p == '|') {
                    p++;
				} else if (p < end && *p == '&') {
					p++;
					duplicate = TRUE;
                }
				operator_text = g_strndup(start, (gsize)(p - start));
				if (op == start + 1 && *start == '2' &&
					(type == BACON_TOKEN_REDIRECT_OUT || type == BACON_TOKEN_REDIRECT_APPEND))
					type = BACON_TOKEN_REDIRECT_ERR;
				g_ptr_array_add(tokens, bacon_token_new(type, operator_text,
					line, col, (guint)(p - start)));
				col += (guint)(p - start);

				/* Keep duplication targets distinguishable from file
				 * names until the redirection parser consumes them. */
				if (duplicate) {
					const gchar *target;
					g_autofree gchar *target_text = NULL;

					while (p < end && (*p == ' ' || *p == '\t')) {
						p++;
						col++;
					}
					target = p;
					while (p < end && g_ascii_isdigit(*p))
						p++;
					if (p == target && p < end && *p == '-')
						p++;
					if (p == target || (p < end && !g_ascii_isspace(*p) &&
										!is_operator_start(*p))) {
						g_ptr_array_unref(tokens);
						return NULL;
					}
					target_text = g_strdup_printf("&%.*s", (gint)(p - target), target);
					g_ptr_array_add(tokens, bacon_token_new(BACON_TOKEN_WORD,
						target_text, line, col, (guint)(p - target)));
					col += (guint)(p - target);
				}
				continue;
            }
        }

        /* Word (possibly with quotes and escapes) */
        {
            GString *word;
            guint start_col;
            gboolean word_globbable;
			gboolean word_present;
			gboolean closed;

            word = g_string_new(NULL);
            start_col = col;
            word_globbable = FALSE;
			word_present = FALSE;
			closed = TRUE;

            while (p < end && *p != ' ' && *p != '\t' && *p != '\n' &&
                   !is_operator_start(*p)) {
                if (*p == '\\' && (p + 1) < end) {
                    /* Escaped character — never counts as a glob char */
                    if (*(p + 1) != '\n') {
                        g_string_append_c(word, *(p + 1));
						word_present = TRUE;
                    }
                    p += 2;
                    col += 2;
                } else if (*p == '$' && (p + 1) < end && *(p + 1) == '\'') {
                    /* $'...' ANSI-C quoting — contents are literal */
                    p += 2;
                    col += 2;
					p = read_ansi_c_quoted(p, end, word, &closed);
					word_present = TRUE;
                    col++;  /* closing quote */
                } else if (*p == '\'') {
                    /* Single-quoted — contents are literal */
                    p++;
                    col++;
					p = read_single_quoted(p, end, word, &closed);
					word_present = TRUE;
                    col++;  /* closing quote */
                } else if (*p == '"') {
                    /* Double-quoted — glob chars inside are literal */
                    p++;
                    col++;
					p = read_double_quoted(p, end, word, &closed);
					word_present = TRUE;
                    col++;  /* closing quote */
                } else {
					/* An IO number is recognized only at token start:
					 * file2>out redirects stdout and retains file2. */
					word_present = TRUE;
                    /* Bare (unquoted) glob metacharacter marks the word
                     * eligible for filename expansion, matching bash:
                     * only unquoted *, ?, and [ trigger globbing. */
                    if (*p == '*' || *p == '?' || *p == '[')
                        word_globbable = TRUE;
                    g_string_append_c(word, *p);
                    p++;
                    col++;
                }
            }

			if (!closed) {
				g_string_free(word, TRUE);
				g_ptr_array_unref(tokens);
				return NULL;
			}
			if (word_present) {
                g_ptr_array_add(tokens,
                                 bacon_token_new_full(BACON_TOKEN_WORD,
                                                      word->str,
                                                      line, start_col,
                                                      (guint)word->len,
                                                      word_globbable));
            }

            g_string_free(word, TRUE);
        }
    }

    /* Append EOF token */
    g_ptr_array_add(tokens,
                     bacon_token_new(BACON_TOKEN_EOF, "", line, col, 0));

    return tokens;
}

/* ---- Arithmetic expansion ---- */

static gchar *expand_variables_internal(BaconParser *self, const gchar *text,
                                        BaconEnvironment *env, gboolean protect);

/*
 * Recursive descent parser for shell arithmetic expressions.
 * Supports: integers, variable references, +, -, *, /, %, **,
 * comparisons (==, !=, <, >, <=, >=), logical (&&, ||, !),
 * bitwise (&, |, ^, ~, <<, >>), ternary (? :), unary +/-,
 * ++ and --, the comma, parentheses, and assignment (=, +=, -=, *=, /=, %=,
 * <<=, >>=, &=, ^=, |=).
 */

typedef struct
{
	const gchar      *pos;
	BaconEnvironment *env;
	gboolean read_only;  /* nothing may be assigned */
	gboolean error;      /* something was to be */
	gboolean by_zero;    /* a division by zero has been read */
	guint skipped;       /* in a part whose value is not wanted, > 0 */
	gboolean malformed;  /* an operand or a ")" is missing */
} ArithCtx;

static long long arith_parse_ternary(ArithCtx *ctx);
static long long arith_parse_comma(ArithCtx *ctx);

static void
arith_skip_ws(ArithCtx *ctx)
{
	/* an expression may go over several lines */
	ctx->pos += strspn(ctx->pos, " \t\n");
}

static long long
arith_lookup_var(ArithCtx *ctx, const gchar *name)
{
	const gchar *val;

	val = bacon_environment_get(ctx->env, name);
	if (val == NULL)
		return 0;
	return strtoll(val, NULL, 0);
}

/*
 * arith_divide:
 *
 * There is no result to give for a zero: the expression is an error, except
 * where it is only read past, as in "n && total / n".
 */
static long long
arith_divide(ArithCtx *ctx, long long left, long long right, gboolean modulo)
{
	if (right == 0) {
		if (ctx->skipped == 0)
			ctx->by_zero = TRUE;
		return 0;
	}
	/* the smallest number has no positive counterpart, and the processor
	 * traps on it */
	if (right == -1)
		return modulo ? 0 : (long long)-(unsigned long long)left;
	return modulo ? left % right : left / right;
}

/* Gives @name a value, unless the assignment is in a part that is skipped or
 * has failed. */
static void
arith_assign(ArithCtx *ctx, const gchar *name, long long value)
{
	gchar text[32];

	if (ctx->skipped > 0 || ctx->by_zero)
		return;
	g_snprintf(text, sizeof(text), "%lld", value);
	bacon_environment_set(ctx->env, name, text);
}

/* Whether an assignment operator comes next. */
static gboolean
arith_at_assignment(ArithCtx *ctx)
{
	const gchar *p = ctx->pos;

	if ((p[0] == '<' && p[1] == '<') || (p[0] == '>' && p[1] == '>'))
		return p[2] == '=';
	if (*p != '\0' && strchr("+-*/%&^|", *p) != NULL)
		return p[1] == '=';
	return p[0] == '=' && p[1] != '=';
}

static long long
arith_parse_atom(ArithCtx *ctx)
{
	long long val;

	arith_skip_ws(ctx);

	/* Parenthesised sub-expression */
	if (*ctx->pos == '(') {
		ctx->pos++;
		val = arith_parse_comma(ctx);
		arith_skip_ws(ctx);
		if (*ctx->pos == ')')
			ctx->pos++;
		else
			ctx->malformed = TRUE;
		return val;
	}

	/* Integer literal */
	if (g_ascii_isdigit(*ctx->pos) ||
	    (*ctx->pos == '0' && (ctx->pos[1] == 'x' || ctx->pos[1] == 'X')))
	{
		gchar *endp;

		errno = 0;
		val = strtoll(ctx->pos, &endp, 0);
		ctx->pos = endp;
		return val;
	}

	/* Variable reference */
	if (g_ascii_isalpha(*ctx->pos) || *ctx->pos == '_') {
		const gchar *start;
		gchar *name;

		start = ctx->pos;
		while (g_ascii_isalnum(*ctx->pos) || *ctx->pos == '_')
			ctx->pos++;
		name = g_strndup(start, (gsize)(ctx->pos - start));

		/* Check for assignment operators */
		arith_skip_ws(ctx);
		if (ctx->read_only && arith_at_assignment(ctx)) {
			ctx->error = TRUE;
			g_free(name);
			return 0;
		}
		if (*ctx->pos == '=' && ctx->pos[1] != '=') {
			ctx->pos++;
			val = arith_parse_ternary(ctx);
			arith_assign(ctx, name, val);
			g_free(name);
			return val;
		}
		if ((ctx->pos[0] == '+' || ctx->pos[0] == '-' ||
		     ctx->pos[0] == '*' || ctx->pos[0] == '/' ||
		     ctx->pos[0] == '%' || ctx->pos[0] == '&' ||
		     ctx->pos[0] == '^' || ctx->pos[0] == '|') &&
		    ctx->pos[1] == '=')
		{
			gchar op;
			long long cur;

			op = ctx->pos[0];
			ctx->pos += 2;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			switch (op) {
			case '+': cur += val; break;
			case '-': cur -= val; break;
			case '*': cur *= val; break;
			case '/': cur = arith_divide(ctx, cur, val, FALSE); break;
			case '%': cur = arith_divide(ctx, cur, val, TRUE); break;
			case '&': cur &= val; break;
			case '^': cur ^= val; break;
			case '|': cur |= val; break;
			}
			arith_assign(ctx, name, cur);
			g_free(name);
			return cur;
		}
		if (ctx->pos[0] == '<' && ctx->pos[1] == '<' &&
		    ctx->pos[2] == '=')
		{
			long long cur;

			ctx->pos += 3;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			cur <<= val;
			arith_assign(ctx, name, cur);
			g_free(name);
			return cur;
		}
		if (ctx->pos[0] == '>' && ctx->pos[1] == '>' &&
		    ctx->pos[2] == '=')
		{
			long long cur;

			ctx->pos += 3;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			cur >>= val;
			arith_assign(ctx, name, cur);
			g_free(name);
			return cur;
		}

		val = arith_lookup_var(ctx, name);
		/* i++ is the value before */
		if ((*ctx->pos == '+' || *ctx->pos == '-') && ctx->pos[1] == *ctx->pos) {
			if (ctx->read_only)
				ctx->error = TRUE;
			else
				arith_assign(ctx, name, *ctx->pos == '+' ? val + 1 : val - 1);
			ctx->pos += 2;
		}
		g_free(name);
		return val;
	}

	/* Unknown character — return 0 */
	ctx->malformed = TRUE;
	return 0;
}

static long long
arith_parse_unary(ArithCtx *ctx)
{
	arith_skip_ws(ctx);

	/* ++i, but "+ +1" and "--1" are signs */
	if ((*ctx->pos == '+' || *ctx->pos == '-') && ctx->pos[1] == *ctx->pos) {
		const gchar *name = ctx->pos + 2 + strspn(ctx->pos + 2, " \t");
		gsize length = strspn(name, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "_");

		if (length > 0 && !g_ascii_isdigit(*name)) {
			g_autofree gchar *copy = g_strndup(name, length);
			long long value = arith_lookup_var(ctx, copy);

			value += *ctx->pos == '+' ? 1 : -1;
			if (ctx->read_only)
				ctx->error = TRUE;
			else
				arith_assign(ctx, copy, value);
			ctx->pos = name + length;
			return value;
		}
	}
	if (*ctx->pos == '-') {
		ctx->pos++;
		return -arith_parse_unary(ctx);
	}
	if (*ctx->pos == '+') {
		ctx->pos++;
		return arith_parse_unary(ctx);
	}
	if (*ctx->pos == '!') {
		ctx->pos++;
		return !arith_parse_unary(ctx);
	}
	if (*ctx->pos == '~') {
		ctx->pos++;
		return ~arith_parse_unary(ctx);
	}
	return arith_parse_atom(ctx);
}

/* ** (power) — right-associative */
static long long
arith_parse_power(ArithCtx *ctx)
{
	long long base;
	long long exp;
	long long result;

	base = arith_parse_unary(ctx);
	arith_skip_ws(ctx);

	if (ctx->pos[0] == '*' && ctx->pos[1] == '*') {
		ctx->pos += 2;
		exp = arith_parse_power(ctx);  /* right-associative */
		result = 1;
		if (exp < 0)
			return 0;  /* integer power — negative exp yields 0 */
		while (exp > 0) {
			result *= base;
			exp--;
		}
		return result;
	}
	return base;
}

/* *, /, % */
static long long
arith_parse_mul(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_power(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (*ctx->pos == '*' && ctx->pos[1] != '*' &&
		    ctx->pos[1] != '=')
		{
			ctx->pos++;
			left *= arith_parse_power(ctx);
		} else if (*ctx->pos == '/' && ctx->pos[1] != '=') {
			ctx->pos++;
			left = arith_divide(ctx, left, arith_parse_power(ctx), FALSE);
		} else if (*ctx->pos == '%' && ctx->pos[1] != '=') {
			ctx->pos++;
			left = arith_divide(ctx, left, arith_parse_power(ctx), TRUE);
		} else {
			break;
		}
	}
	return left;
}

/* +, - */
static long long
arith_parse_add(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_mul(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (*ctx->pos == '+' && ctx->pos[1] != '=') {
			ctx->pos++;
			left += arith_parse_mul(ctx);
		} else if (*ctx->pos == '-' && ctx->pos[1] != '=') {
			ctx->pos++;
			left -= arith_parse_mul(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* <<, >> */
static long long
arith_parse_shift(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_add(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '<' && ctx->pos[1] == '<' &&
		    ctx->pos[2] != '=')
		{
			ctx->pos += 2;
			left <<= arith_parse_add(ctx);
		} else if (ctx->pos[0] == '>' && ctx->pos[1] == '>' &&
		           ctx->pos[2] != '=')
		{
			ctx->pos += 2;
			left >>= arith_parse_add(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* <, <=, >, >= */
static long long
arith_parse_relational(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_shift(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '<' && ctx->pos[1] == '=') {
			ctx->pos += 2;
			left = left <= arith_parse_shift(ctx);
		} else if (ctx->pos[0] == '>' && ctx->pos[1] == '=') {
			ctx->pos += 2;
			left = left >= arith_parse_shift(ctx);
		} else if (ctx->pos[0] == '<' && ctx->pos[1] != '<') {
			ctx->pos++;
			left = left < arith_parse_shift(ctx);
		} else if (ctx->pos[0] == '>' && ctx->pos[1] != '>') {
			ctx->pos++;
			left = left > arith_parse_shift(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* ==, != */
static long long
arith_parse_equality(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_relational(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '=' && ctx->pos[1] == '=') {
			ctx->pos += 2;
			left = left == arith_parse_relational(ctx);
		} else if (ctx->pos[0] == '!' && ctx->pos[1] == '=') {
			ctx->pos += 2;
			left = left != arith_parse_relational(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* & (bitwise AND) */
static long long
arith_parse_bitand(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_equality(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '&' && ctx->pos[1] != '&' &&
		    ctx->pos[1] != '=')
		{
			ctx->pos++;
			left &= arith_parse_equality(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* ^ (bitwise XOR) */
static long long
arith_parse_bitxor(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_bitand(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '^' && ctx->pos[1] != '=') {
			ctx->pos++;
			left ^= arith_parse_bitand(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* | (bitwise OR) */
static long long
arith_parse_bitor(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_bitxor(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '|' && ctx->pos[1] != '|' &&
		    ctx->pos[1] != '=')
		{
			ctx->pos++;
			left |= arith_parse_bitxor(ctx);
		} else {
			break;
		}
	}
	return left;
}

/* && (logical AND) */
static long long
arith_parse_logand(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_bitor(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '&' && ctx->pos[1] == '&') {
			gboolean skip = left == 0;

			ctx->pos += 2;
			ctx->skipped += skip;
			left = arith_parse_bitor(ctx) != 0 && !skip;
			ctx->skipped -= skip;
		} else {
			break;
		}
	}
	return left;
}

/* || (logical OR) */
static long long
arith_parse_logor(ArithCtx *ctx)
{
	long long left;

	left = arith_parse_logand(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (ctx->pos[0] == '|' && ctx->pos[1] == '|') {
			gboolean skip = left != 0;

			ctx->pos += 2;
			ctx->skipped += skip;
			left = arith_parse_logand(ctx) != 0 || skip;
			ctx->skipped -= skip;
		} else {
			break;
		}
	}
	return left;
}

/* ternary: expr ? expr : expr */
static long long
arith_parse_ternary(ArithCtx *ctx)
{
	long long cond;

	cond = arith_parse_logor(ctx);

	arith_skip_ws(ctx);
	if (*ctx->pos == '?') {
		long long if_true;
		long long if_false;

		ctx->pos++;
		ctx->skipped += cond == 0;
		if_true = arith_parse_ternary(ctx);
		ctx->skipped -= cond == 0;
		arith_skip_ws(ctx);
		if (*ctx->pos == ':')
			ctx->pos++;
		ctx->skipped += cond != 0;
		if_false = arith_parse_ternary(ctx);
		ctx->skipped -= cond != 0;
		return cond ? if_true : if_false;
	}
	return cond;
}

/* a, b: both are evaluated, and the last one is the value */
static long long
arith_parse_comma(ArithCtx *ctx)
{
	long long value = arith_parse_ternary(ctx);

	for (;;) {
		arith_skip_ws(ctx);
		if (*ctx->pos != ',')
			return value;
		ctx->pos++;
		value = arith_parse_ternary(ctx);
	}
}

/*
 * arith_evaluate:
 * @expr: the arithmetic expression string (content between $(( and )))
 * @env: the shell environment for variable lookups and assignments
 *
 * Evaluates a shell arithmetic expression and returns the result
 * as a newly allocated string.
 */
static gchar *
arith_evaluate(BaconParser      *self,
               const gchar      *expr,
               BaconEnvironment *env)
{
	return g_strdup_printf("%lld", bacon_parser_eval_arithmetic(self, expr, env));
}

/*
 * arith_nests_deeply:
 *
 * The evaluator recurses at a parenthesis, a prefix, "**", "?" and "=".
 * With values in the expression, how often is not up to who wrote it, and the
 * stack is finite.  A long sum does not recurse.
 */
static gboolean
arith_nests_deeply(const gchar *text)
{
	guint levels = 0;
	gchar previous = '(';

	for (; *text != '\0' && levels <= 1024; text++) {
		if (g_ascii_isspace(*text))
			continue;
		if (strchr("(!~?=", *text) != NULL || (*text == '*' && previous == '*') ||
		    (strchr("+-", *text) != NULL && !g_ascii_isalnum(previous) &&
		     strchr("_)]", previous) == NULL))
			levels++;
		previous = *text;
	}
	return levels > 1024;
}

/* The one thing an expression cannot give a value for. */
static void
arithmetic_error(BaconParser *self, const gchar *expression)
{
	BaconParserPrivate *priv = bacon_parser_get_instance_private(self);

	if (priv->shell != NULL)
		bacon_shell_report_arithmetic_error(priv->shell, expression, "division by 0");
	else
		g_printerr("bacon: %s: division by 0\n", expression);
}

/*
 * bacon_parser_eval_arithmetic:
 *
 * Public wrapper around arith_evaluate for use by (( )) commands.
 * Returns the integer result of the expression.
 */
long long
bacon_parser_eval_arithmetic(BaconParser      *self,
                              const gchar     *expr,
                              BaconEnvironment *env)
{
	ArithCtx ctx = { NULL, NULL, FALSE, FALSE, FALSE, 0, FALSE };
	g_autofree gchar *expanded = NULL;
	long long value;

	/* A name needs no "$" here, but may have one, and ${x:-1} is as good. */
	expanded = expand_variables_internal(self, expr, env, FALSE);
	if (arith_nests_deeply(expanded)) {
		g_printerr("bacon: %.40s...: expression nests too deeply\n", expanded);
		return 0;
	}
	ctx.pos = expanded;
	ctx.env = env;
	value = arith_parse_comma(&ctx);
	if (!ctx.by_zero)
		return value;

	/* 0 was the result, and the script went on with it */
	g_strstrip(expanded);
	arithmetic_error(self, expanded);
	return 0;
}

const gchar *
bacon_parser_eval_integer(const gchar *text, BaconEnvironment *env, long long *value)
{
	ArithCtx ctx = { NULL, NULL, FALSE, FALSE, FALSE, 0, FALSE };

	*value = 0;
	ctx.pos = text;
	ctx.env = env;
	arith_skip_ws(&ctx);
	if (*ctx.pos == '\0')
		return NULL;
	if (arith_nests_deeply(text))
		return "expression nests too deeply";
	*value = arith_parse_comma(&ctx);
	arith_skip_ws(&ctx);
	if (ctx.by_zero)
		return "division by 0";
	return ctx.malformed || *ctx.pos != '\0' ? "syntax error in expression" : NULL;
}

/*
 * counts_characters:
 *
 * As in bash LC_ALL, LC_CTYPE or LANG says whether a character is a byte, so
 * that `LC_ALL=C` in a script asks for the size.
 */
static gboolean
counts_characters(BaconEnvironment *env)
{
	static const gchar *const names[] = { "LC_ALL", "LC_CTYPE", "LANG" };
	guint i;

	for (i = 0; i < G_N_ELEMENTS(names); i++) {
		const gchar *locale = bacon_environment_get(env, names[i]);
		const gchar *charset;

		if (locale == NULL || *locale == '\0')
			continue;
		charset = strchr(locale, '.');
		return charset != NULL && (g_ascii_strncasecmp(charset, ".utf-8", 6) == 0 ||
		                           g_ascii_strncasecmp(charset, ".utf8", 5) == 0);
	}
	return FALSE;
}

/*
 * match_locale:
 *
 * fnmatch() counts in the locale of the process, which is the host's when the
 * shell is embedded. The shell's own says what a "?" is, for this thread only.
 *
 * Returns: what to hand uselocale() afterwards
 */
static locale_t
match_locale(gboolean characters)
{
	static gsize ready = 0;
	static locale_t locales[2];

	if (g_once_init_enter(&ready)) {
		locales[0] = newlocale(LC_CTYPE_MASK, "C", (locale_t)0);
		locales[1] = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
		g_once_init_leave(&ready, 1);
	}
	/* zero, which changes nothing, on a system without C.UTF-8 */
	return uselocale(locales[characters ? 1 : 0]);
}

/* The character after the one at @p; a byte that is part of none is one. */
static const gchar *
next_character(const gchar *p, gboolean characters)
{
	if (!characters || (gint)g_utf8_get_char_validated(p, -1) < 0)
		return p + 1;
	return g_utf8_next_char(p);
}

/* How long @value is, which ${#x} and ${x:offset} count in. */
static gsize
count_characters(const gchar *value, BaconEnvironment *env)
{
	gboolean characters = counts_characters(env);
	gsize count = 0;

	for (; *value != '\0'; value = next_character(value, characters))
		count++;
	return count;
}

/* What a subscript may be at most: elements are stored without gaps, and
 * the expression is parsed by recursion. */
#define SUBSCRIPT_MAX_INDEX  (1 << 24)
#define SUBSCRIPT_MAX_LENGTH (1024)

/*
 * bacon_parser_eval_subscript:
 * @self: a parser
 * @name: the array
 * @subscript: the subscript with everything in it expanded
 * @env: the variables
 * @index: (out): the element meant
 *
 * An index is an arithmetic expression, and part of it is the value of a
 * variable.  So it only reads: `i='PATH=0'; ${a[$i]}` assigns nothing, and
 * a variable named in it is its number and is not evaluated again.
 *
 * Returns: whether it is an index; when not, that has been reported
 */
gboolean
bacon_parser_eval_subscript(BaconParser      *self,
                            const gchar      *name,
                            const gchar      *subscript,
                            BaconEnvironment *env,
                            guint            *index)
{
	ArithCtx ctx = { NULL, NULL, TRUE, FALSE, FALSE, 0, FALSE };
	GPtrArray *array = bacon_environment_get_array(env, name);
	long long value = 0;

	(void)self;
	ctx.pos = subscript;
	ctx.env = env;
	if (strlen(subscript) > SUBSCRIPT_MAX_LENGTH)
		ctx.error = TRUE;
	else
		value = arith_parse_ternary(&ctx);
	arith_skip_ws(&ctx);

	/* a[-1] is the last one */
	if (value < 0 && array != NULL)
		value += array->len;
	if (ctx.error || ctx.by_zero || *ctx.pos != '\0' || value < 0 || value > SUBSCRIPT_MAX_INDEX) {
		g_printerr("bacon: %s[%.*s]: bad array subscript\n", name,
		           SUBSCRIPT_MAX_LENGTH, subscript);
		return FALSE;
	}
	*index = (guint)value;
	return TRUE;
}

/* ---- Variable expansion ---- */

/*
 * expand_subscript:
 *
 * Expands the subscript whose "[" is at @bracket and removes its quotes.
 * What a value holds is neither a quote nor the end of the subscript.
 */
static gchar *
expand_subscript(BaconParser *self, const gchar *bracket, BaconEnvironment *env)
{
	g_autofree gchar *source = NULL;
	g_autofree gchar *decoded = NULL;
	g_autofree gchar *quoted = NULL;
	g_autofree gchar *expanded = NULL;
	gchar *subscript = NULL;
	const gchar *end = bacon_scan_index(bracket);

	/* as the target of an assignment, where nothing is split */
	source = g_strdup_printf("a%.*s=", (gint)(end - bracket), bracket);
	decoded = bacon_parser_decode_ansi_c(source);
	quoted = bacon_scan_quote_subscripts(decoded != NULL ? decoded : source);
	expanded = expand_variables_internal(self, quoted, env, TRUE);
	if (bacon_scan_subscript(expanded + 1, &subscript) == NULL)
		return g_strdup("");
	return subscript;
}

/*
 * parameter_subscript:
 *
 * Returns the "[" of @parameter when it is written name[subscript].
 */
static const gchar *
parameter_subscript(const gchar *parameter)
{
	const gchar *p = parameter;

	while (g_ascii_isalnum(*p) || *p == '_')
		p++;
	return p > parameter && *p == '[' && bacon_scan_index(p) != NULL ? p : NULL;
}

/*
 * get_parameter:
 * @parameter: a name, or name[subscript] as it is written
 *
 * Returns: (nullable) (transfer none): its value, or NULL when it has none
 */
static const gchar *
get_parameter(BaconParser *self, BaconEnvironment *env, const gchar *parameter)
{
	const gchar *bracket = parameter_subscript(parameter);
	g_autofree gchar *name = NULL;
	g_autofree gchar *subscript = NULL;
	guint index;

	if (bracket == NULL) {
		const gchar *value = bacon_environment_get(env, parameter);

		/* The name of an array alone is its first element. */
		return value != NULL ? value :
		       bacon_environment_get_array_element(env, parameter, 0);
	}

	name = g_strndup(parameter, (gsize)(bracket - parameter));
	subscript = expand_subscript(self, bracket, env);
	if (bacon_environment_get_assoc(env, name) != NULL)
		return bacon_environment_get_assoc_element(env, name, subscript);
	if (!bacon_parser_eval_subscript(self, name, subscript, env, &index))
		return NULL;
	return bacon_environment_get_array_element(env, name, index);
}

/* The other way about, for ${name:=value}. */
static void
set_parameter(BaconParser *self, BaconEnvironment *env, const gchar *parameter,
              const gchar *value)
{
	const gchar *bracket = parameter_subscript(parameter);
	g_autofree gchar *name = NULL;
	g_autofree gchar *subscript = NULL;
	guint index;

	if (bracket == NULL) {
		bacon_environment_set(env, parameter, value);
		return;
	}
	name = g_strndup(parameter, (gsize)(bracket - parameter));
	subscript = expand_subscript(self, bracket, env);
	if (bacon_environment_get_assoc(env, name) != NULL)
		bacon_environment_set_assoc_element(env, name, subscript, value);
	else if (bacon_parser_eval_subscript(self, name, subscript, env, &index))
		bacon_environment_set_array_element(env, name, index, value);
}

/*
 * run_cmdsub_in_shell:
 * @self: the parser (used to reach the attached #BaconShell)
 * @cmd: the command string to execute
 *
 * Executes @cmd in the current bacon shell context — so shell
 * functions, aliases, builtins, and shell variables are all visible,
 * matching bash semantics for $() and `` substitution — and captures
 * the command's stdout.
 *
 * This is done by forking a child that redirects its stdout to a pipe
 * and calls bacon_shell_execute_line() on @cmd, then exits with the
 * last status.  The parent reads the pipe and trims trailing newlines.
 *
 * If the parser has no attached shell (e.g. standalone use for
 * analysis), it falls back to /bin/sh -c, preserving the previous
 * behavior.
 *
 * Returns: a newly allocated string (trailing newlines trimmed, never
 *   %NULL).  Free with g_free().
 */
static gchar *
run_cmdsub_in_shell(BaconParser *self, const gchar *cmd)
{
    BaconParserPrivate *pp;
    gchar *output;

    g_return_val_if_fail(cmd != NULL, g_strdup(""));

    pp = bacon_parser_get_instance_private(self);

    /* No attached shell: fall back to /bin/sh -c (previous behavior). */
    if (pp->shell == NULL) {
        gchar *std_out;
        gint exit_status;
        gchar *argv[4];
        GError *err;

        std_out = NULL;
        exit_status = 0;
        err = NULL;
        argv[0] = "/bin/sh";
        argv[1] = "-c";
        argv[2] = (gchar *)cmd;
        argv[3] = NULL;

        if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL,
                         NULL, NULL, &std_out, NULL, &exit_status, &err)) {
            output = std_out != NULL ? std_out : g_strdup("");
        } else {
            g_clear_error(&err);
            output = g_strdup("");
        }
    } else {
        int pipefd[2];
        pid_t pid;

        if (!bacon_child_pipe(pipefd))
            return g_strdup("");

        /* `set -e` is for the command around it, as in bash. */
        pid = bacon_shell_start_script(pp->shell, cmd, BACON_FLAG_ERREXIT,
                                       -1, pipefd[1], pipefd[0]);
        if (pid < 0) {
            close(pipefd[0]);
            close(pipefd[1]);
            return g_strdup("");
        }

        /* Parent: read everything the child wrote. */
        {
            GString *buf;
            gchar tmp[4096];
            ssize_t n;
            int status;
            pid_t w;

            close(pipefd[1]);
            buf = g_string_new(NULL);
            n = 0;
            while ((n = read(pipefd[0], tmp, sizeof(tmp))) > 0)
                g_string_append_len(buf, tmp, (gsize)n);
            close(pipefd[0]);

            do {
                w = waitpid(pid, &status, 0);
            } while (w == -1 && errno == EINTR);
            bacon_shell_set_substitution_status(pp->shell,
                w <= 0 ? 1 : WIFEXITED(status) ? WEXITSTATUS(status) :
                128 + WTERMSIG(status));

            output = g_string_free(buf, FALSE);
        }
    }

    /* Trim trailing newlines (bash strips them from command output). */
    {
        gsize len;

        len = strlen(output);
        while (len > 0 && output[len - 1] == '\n') {
            output[len - 1] = '\0';
            len--;
        }
    }

    return output;
}

/*
 * glob_match_substr:
 * @pattern: a shell glob pattern (supports *, ?, [...] via fnmatch)
 * @substr: the candidate substring to test
 *
 * Returns %TRUE if @pattern matches @substr in full.
 */
static gboolean
glob_match_substr(const gchar *pattern,
                  const gchar *substr)
{
    return (fnmatch(pattern, substr, 0) == 0);
}

/*
 * glob_replace:
 * @value: the string to operate on
 * @pattern: a shell glob pattern
 * @replacement: the string to substitute for each match
 * @global: %TRUE for ${var//pat/rep} (all matches), %FALSE for first
 * @anchor: 0 = no anchor, '#' = match at start, '%' = match at end
 *
 * Replaces matches of @pattern in @value with @replacement, using glob
 * (fnmatch) semantics so patterns like `a?c`, `[abc]`, and `[^0-9]` work
 * as in bash.  Matches are non-empty and leftmost-longest; `#` anchors
 * the match to the start of @value, `%` to the end.  An empty pattern
 * with an anchor inserts @replacement at that end (bash behavior).
 *
 * Returns: a newly allocated result string.  Free with g_free().
 */
static gchar *
glob_replace(const gchar *value,
             const gchar *pattern,
             const gchar *replacement,
             gboolean     global,
             gchar        anchor)
{
    gsize len;
    gsize start;
    GString *out;

    g_return_val_if_fail(value != NULL, g_strdup(""));
    g_return_val_if_fail(pattern != NULL, g_strdup(value));
    g_return_val_if_fail(replacement != NULL, g_strdup(value));

    len = strlen(value);
    out = g_string_new(NULL);

    if (pattern[0] == '\0') {
        /* Empty pattern: anchored forms insert at the end; otherwise
         * leave the value unchanged (matches bash). */
        if (anchor == '#') {
            g_string_append(out, replacement);
            g_string_append(out, value);
        } else if (anchor == '%') {
            g_string_append(out, value);
            g_string_append(out, replacement);
        } else {
            g_string_append(out, value);
        }
        return g_string_free(out, FALSE);
    }

    if (anchor == '#') {
        /* Longest prefix match. */
        gsize j;
        gboolean matched = FALSE;

        for (j = len; j > 0; j--) {
            gchar *sub = g_strndup(value, j);
            gboolean m = glob_match_substr(pattern, sub);
            g_free(sub);
            if (m) {
                g_string_append(out, replacement);
                g_string_append(out, value + j);
                matched = TRUE;
                break;
            }
        }
        if (!matched)
            g_string_append(out, value);
        return g_string_free(out, FALSE);
    }

    if (anchor == '%') {
        /* Longest suffix match: scan the start index upward and take
         * the first (smallest start = longest) non-empty suffix that
         * matches. */
        gsize i;
        gboolean matched = FALSE;

        for (i = 0; i < len; i++) {
            gchar *sub = g_strndup(value + i, len - i);
            gboolean m = glob_match_substr(pattern, sub);
            g_free(sub);
            if (m) {
                g_string_append_len(out, value, (gssize)i);
                g_string_append(out, replacement);
                matched = TRUE;
                break;
            }
        }
        if (!matched)
            g_string_append(out, value);
        return g_string_free(out, FALSE);
    }

    /* Unanchored: leftmost start with a non-empty match; longest match
     * at that start.  For global, repeat non-overlappingly. */
    start = 0;
    while (start <= len) {
        gsize j;
        gboolean matched = FALSE;

        for (j = len; j > start; j--) {
            gchar *sub = g_strndup(value + start, j - start);
            gboolean m = glob_match_substr(pattern, sub);
            g_free(sub);
            if (m) {
                g_string_append(out, replacement);
                start = j;
                matched = TRUE;
                break;
            }
        }
        if (matched) {
            if (!global) {
                /* Append the unmatched tail and finish. */
                g_string_append(out, value + start);
                break;
            }
            /* global: continue scanning after the replaced region. */
            continue;
        }
        if (start < len)
            g_string_append_c(out, value[start]);
        start++;
    }

    return g_string_free(out, FALSE);
}

/**
 * append_expansion:
 * @out: serialized shell words
 * @value: expansion data
 * @length: byte count, or -1 for a terminated string
 * @quoted: expansion occurs inside double quotes
 * @protect: preserve data through the later tokenizer
 * @ifs: (nullable): field separators, or NULL for the shell default
 *
 * Expansion results are data, never new operators or quote delimiters.
 * Keep unquoted whitespace/globs eligible for splitting/pathname expansion.
 */
static void
append_expansion(GString *out, const gchar *value, gssize length,
				 gboolean quoted, gboolean protect, const gchar *ifs)
{
	gssize i;

	if (length < 0)
		length = (gssize)strlen(value);
	if (ifs == NULL)
		ifs = " \t\n";
	for (i = 0; i < length; i++) {
		gchar c = value[i];
		if (protect && !quoted && strchr(ifs, c) != NULL) {
			gboolean nonwhite = strchr(" \t\n", c) == NULL;

			/* IFS whitespace adjoining a non-whitespace separator is
			 * part of that separator. Non-whitespace separators retain
			 * empty fields, including a leading empty field. */
			if (!nonwhite) {
				while (i + 1 < length && strchr(ifs, value[i + 1]) != NULL &&
					   strchr(" \t\n", value[i + 1]) != NULL)
					i++;
				if (i + 1 < length && strchr(ifs, value[i + 1]) != NULL) {
					i++;
					nonwhite = TRUE;
				}
			}
			while (i + 1 < length && strchr(ifs, value[i + 1]) != NULL &&
				   strchr(" \t\n", value[i + 1]) != NULL)
				i++;
			g_string_append(out, nonwhite ? "'' " : " ");
			continue;
		}
		/* Whitespace excluded from IFS is literal. Quote it rather
		 * than using backslash-newline, which means continuation. */
		if (protect && !quoted && strchr(" \t\n", c) != NULL) {
			g_string_append_c(out, '\'');
			g_string_append_c(out, c);
			g_string_append_c(out, '\'');
			continue;
		}
		if (protect && (strchr("\\\"$`", c) != NULL ||
						(!quoted && strchr("';&|()<>#", c) != NULL)))
			g_string_append_c(out, '\\');
		g_string_append_c(out, c);
	}
}

/*
 * append_field_break:
 *
 * Joins two elements of $@, $* or an array.  Quoted "$@" and "${a[@]}"
 * keep each element a word of its own (@fields); everywhere else the
 * separator is data like the elements, so it can neither split the value
 * of an assignment nor, with IFS=';', end the command.
 */
static void
append_field_break(GString *out, gchar separator, gboolean fields,
                   gboolean quoted, gboolean protect, const gchar *ifs)
{
	if (fields && quoted && protect)
		g_string_append(out, "\" \"");
	else
		append_expansion(out, &separator, 1, quoted, protect, ifs);
}

/*
 * is_lone_quoted_word:
 *
 * Whether the expansion from @start to @end is all there is between two
 * double quotes that make up a whole word.  Such a "$@" or "${a[@]}" with
 * no elements is no word at all; beside other text it is an empty string.
 */
static gboolean
is_lone_quoted_word(const gchar *text, const gchar *start, const gchar *end)
{
	return start > text && start[-1] == '"' && end[0] == '"' &&
	       (start - 1 == text || g_ascii_isspace(start[-2]) || start[-2] == '(') &&
	       (end[1] == '\0' || g_ascii_isspace(end[1]) || is_operator_start(end[1]));
}

/* The source range of one assignment, name and subscript included. */
typedef struct {
	const gchar *start;
	const gchar *end;
} ValueRange;

/*
 * find_assignment_values:
 * @text: a statement that has not been expanded
 *
 * Finds the assignments at the start of a command, and
 * those given to export, declare, typeset, local and readonly.  Nothing
 * is split inside one, neither in the value nor in a subscript: `x=$y`
 * takes all of $y, whatever blanks it holds.
 * An array literal is not a single value; its elements are split.
 */
static GArray *
find_assignment_values(const gchar *text)
{
	static const gchar *declares[] = {
		"export", "declare", "typeset", "local", "readonly", NULL
	};
	GArray *ranges = g_array_new(FALSE, FALSE, sizeof(ValueRange));
	const gchar *p = text;
	gboolean expect = TRUE;     /* an assignment may stand here */
	gboolean declaring = FALSE;

	while (*p != '\0') {
		const gchar *value;
		const gchar *end;

		if (g_ascii_isspace(*p) || strchr(";|&()<>", *p) != NULL) {
			if (strchr(" \t<>", *p) == NULL) {
				expect = TRUE;
				declaring = FALSE;
			}
			p++;
			continue;
		}

		value = expect ? bacon_scan_assignment(p) : NULL;
		if (value != NULL && *value == '(') {
			end = bacon_scan_paren(value + 1);
			p = end != NULL ? end + 1 : value + 1;
			continue;
		}

		end = bacon_scan_word(p);
		if (value != NULL) {
			ValueRange range;

			range.start = p;
			range.end = end;
			g_array_append_val(ranges, range);
		} else if (expect && !declaring) {
			g_autofree gchar *word = g_strndup(p, (gsize)(end - p));

			declaring = g_strv_contains(declares, word);
			expect = declaring;
		}
		p = end;
	}
	return ranges;
}

/* The separators a value is split at: none inside an assignment. */
static const gchar *
field_ifs(BaconEnvironment *env, gboolean in_assignment)
{
	return in_assignment ? "" : bacon_environment_get(env, "IFS");
}

/* ---- ${parameter} and its operators ---- */

/* Where the value of an expansion goes, and as what. */
typedef struct {
	BaconParser      *parser;
	BaconEnvironment *env;
	GString          *out;
	gboolean          quoted;
	gboolean          protect;
	gboolean          assignment;
} Expansion;

static void
add_value(Expansion *x, const gchar *value, gssize length)
{
	append_expansion(x->out, value, length, x->quoted, x->protect,
	                 field_ifs(x->env, x->assignment));
}

static void
expansion_error(Expansion *x, const gchar *parameter, const gchar *message,
                gint status)
{
	BaconParserPrivate *priv = bacon_parser_get_instance_private(x->parser);

	if (priv->shell != NULL)
		bacon_shell_report_expansion_error(priv->shell, parameter, message, status);
	else
		g_printerr("bacon: %s: %s\n", parameter, message);
}

/*
 * add_source:
 * @quoted: whether the @length bytes at @source stand between double quotes
 *
 * Expands a piece of the word of ${x:-word}.
 */
static void
add_source(Expansion *x, const gchar *source, gsize length, gboolean quoted)
{
	g_autofree gchar *text = g_strndup(source, length);
	g_autofree gchar *expanded = NULL;
	gsize size;

	if (!quoted && !x->assignment) {
		expanded = expand_variables_internal(x->parser, text, x->env, TRUE);
		g_string_append(x->out, expanded);
		return;
	}
	if (*source != '\'' && *source != '"') {
		gchar *between = g_strconcat("\"", text, "\"", NULL);

		g_free(text);
		text = between;
	}
	expanded = expand_variables_internal(x->parser, text, x->env, TRUE);
	size = strlen(expanded);
	/* Quotes that are open already are not opened again; "$@" with no
	 * parameters has lost its own. */
	if (!quoted)
		g_string_append(x->out, expanded);
	else if (size >= 2)
		g_string_append_len(x->out, expanded + 1, (gssize)size - 2);
}

/*
 * add_word:
 *
 * Adds the word of ${x:-word} or ${x:+word}.  It is source like the text
 * around it: its quotes group, and what is not quoted is split.
 */
static void
add_word(Expansion *x, const gchar *word)
{
	g_autofree gchar *source = NULL;
	const gchar *p;

	source = x->quoted ? g_strdup(word) :
	         bacon_parser_expand_tilde(x->parser, word);
	p = word = source;

	if (!x->protect) {
		g_autofree gchar *expanded = NULL;

		expanded = expand_variables_internal(x->parser, word, x->env, FALSE);
		add_value(x, expanded, -1);
		return;
	}

	while (*p != '\0') {
		const gchar *end = bacon_scan_expansion(p, x->quoted);

		if (end == NULL && !x->quoted && (*p == '\'' || *p == '"'))
			end = bacon_scan_quoted(p);
		if (end != NULL) {
			add_source(x, p, (gsize)(end - p), x->quoted);
			p = end;
		} else if (x->quoted && *p == '"') {
			p++; /* within quotes already */
		} else if (*p == '\\' && p[1] != '\0' &&
		           (!x->quoted || strchr("$`\"\\}", p[1]) != NULL)) {
			if (x->quoted)
				add_value(x, p + 1, 1);
			else
				g_string_append_len(x->out, p, 2);
			p += 2;
		} else {
			add_value(x, p, 1);
			p++;
		}
	}
}

/* The value of the word of ${x:=word}, which is assigned as well. */
static gchar *
word_value(Expansion *x, const gchar *word)
{
	Expansion copy = *x;
	g_autofree gchar *serialized = NULL;
	g_autoptr(GPtrArray) tokens = NULL;
	BaconToken *token;

	if (!x->protect)
		return expand_variables_internal(x->parser, word, x->env, FALSE);

	/* As the value of an assignment, where nothing is split. */
	copy.out = g_string_new(x->quoted ? "\"" : NULL);
	copy.assignment = TRUE;
	add_word(&copy, word);
	if (x->quoted)
		g_string_append_c(copy.out, '"');
	serialized = g_string_free(copy.out, FALSE);
	tokens = bacon_parser_tokenize(x->parser, serialized);
	token = tokens != NULL && tokens->len > 0 ? g_ptr_array_index(tokens, 0) : NULL;
	return g_strdup(token != NULL && token->type == BACON_TOKEN_WORD ? token->text : "");
}

/* The position after the name or special parameter at @p and its
 * subscript: the operator is there and nowhere else. */
static const gchar *
parameter_end(const gchar *p)
{
	const gchar *end = p;

	if (*p != '\0' && strchr("@*?$!#-", *p) != NULL)
		return p + 1;
	if (g_ascii_isdigit(*p)) {
		while (g_ascii_isdigit(*end))
			end++;
		return end;
	}
	while (g_ascii_isalnum(*end) || *end == '_')
		end++;
	if (end > p && *end == '[' && bacon_scan_index(end) != NULL)
		end = bacon_scan_index(end);
	return end;
}

/*
 * parameter_values:
 * @name: a parameter as it is written
 * @list: whether it stands for all the elements of something
 *
 * Returns: its values; a parameter that is not set has none
 */
static GPtrArray *
parameter_values(Expansion *x, const gchar *name, gboolean list)
{
	GPtrArray *values = g_ptr_array_new_with_free_func(g_free);
	const gchar *bracket = strchr(name, '[');
	guint i;

	if (!list) {
		const gchar *value;

		if (strchr("?$!-", *name) != NULL) {
			g_autofree gchar *source = g_strconcat("$", name, NULL);
			gchar *special = expand_variables_internal(x->parser, source,
			                                           x->env, FALSE);

			if (*special != '\0' || *name != '!')
				g_ptr_array_add(values, special);
			else
				g_free(special);
			return values;
		}
		value = get_parameter(x->parser, x->env, name);
		if (value != NULL)
			g_ptr_array_add(values, g_strdup(value));
	} else if (bracket == NULL) {
		for (i = 1; ; i++) {
			gchar key[16];
			const gchar *value;

			g_snprintf(key, sizeof(key), "%u", i);
			value = bacon_environment_get(x->env, key);
			if (value == NULL)
				break;
			g_ptr_array_add(values, g_strdup(value));
		}
	} else {
		g_autofree gchar *array_name = g_strndup(name, (gsize)(bracket - name));
		GPtrArray *array = bacon_environment_get_array(x->env, array_name);
		GHashTable *map = bacon_environment_get_assoc(x->env, array_name);

		for (i = 0; array != NULL && i < array->len; i++) {
			if (g_ptr_array_index(array, i) != NULL)
				g_ptr_array_add(values, g_strdup(g_ptr_array_index(array, i)));
		}
		if (array == NULL && map != NULL) {
			GHashTableIter iter;
			gpointer value;

			g_hash_table_iter_init(&iter, map);
			while (g_hash_table_iter_next(&iter, NULL, &value))
				g_ptr_array_add(values, g_strdup(value));
		}
	}
	return values;
}

/*
 * eval_offset:
 * @source: an offset or a length in ${x:offset:length}
 *
 * An arithmetic expression that, like a subscript, only reads.
 */
static gboolean
eval_offset(Expansion *x, const gchar *source, long long *value)
{
	g_autofree gchar *text = NULL;
	ArithCtx ctx = { NULL, NULL, TRUE, FALSE, FALSE, 0, FALSE };

	text = expand_variables_internal(x->parser, source, x->env, FALSE);
	*value = 0;
	ctx.pos = text;
	ctx.env = x->env;
	if (strlen(text) <= SUBSCRIPT_MAX_LENGTH) {
		*value = arith_parse_ternary(&ctx);
		arith_skip_ws(&ctx);
		if (ctx.by_zero) {
			arithmetic_error(x->parser, source);
			return FALSE;
		}
		if (!ctx.error && *ctx.pos == '\0')
			return TRUE;
	}
	expansion_error(x, source, "bad substring expression", 1);
	return FALSE;
}

/*
 * cut_values:
 * @range: OFFSET or OFFSET:LENGTH
 * @positional: whether the values are "$@", which counts from $1
 *
 * Leaves the elements or, of a single value, the characters asked for.
 */
static gboolean
cut_values(Expansion *x, GPtrArray *values, const gchar *range, gboolean list,
           gboolean positional)
{
	g_autofree gchar *offset_source = NULL;
	const gchar *p = range;
	long long offset;
	long long length = 0;
	long long total;
	long long end;
	guint level = 0;

	/* The ":" of (a ? b : c) and of ${y:1} are not this one. */
	while (*p != '\0' && (*p != ':' || level > 0)) {
		const gchar *next = bacon_scan_substitution(p, x->quoted);

		if (*p == '(' || *p == '?')
			level++;
		else if ((*p == ')' || *p == ':') && level > 0)
			level--;
		p = next != NULL ? next : p + 1;
	}
	offset_source = g_strndup(range, (gsize)(p - range));
	if (!eval_offset(x, offset_source, &offset) ||
	    (*p == ':' && !eval_offset(x, p + 1, &length)))
		return FALSE;

	if (positional) {
		const gchar *zero = bacon_environment_get(x->env, "0");

		g_ptr_array_insert(values, 0, g_strdup(zero != NULL ? zero : "bacon"));
	}
	total = list ? (long long)values->len :
	        values->len > 0 ? (long long)count_characters(g_ptr_array_index(values, 0),
	                                                      x->env) : 0;
	if (offset < 0)
		offset += total;
	if (offset < 0 || offset > total)
		offset = end = total;
	else if (*p != ':' || length > total - offset)
		end = total;
	else
		end = length < 0 ? total + length : offset + length;
	if (end < offset || (list && *p == ':' && length < 0)) {
		if (values->len == 0)
			return TRUE;
		expansion_error(x, p + 1, "substring expression < 0", 1);
		return FALSE;
	}

	if (list) {
		g_ptr_array_set_size(values, (gint)end);
		if (offset > 0)
			g_ptr_array_remove_range(values, 0, (guint)offset);
	} else if (values->len > 0) {
		gchar *value = g_ptr_array_index(values, 0);
		gboolean characters = counts_characters(x->env);
		const gchar *from = value;
		const gchar *to;

		for (end -= offset; offset > 0; offset--)
			from = next_character(from, characters);
		for (to = from; end > 0; end--)
			to = next_character(to, characters);
		values->pdata[0] = g_strndup(from, (gsize)(to - from));
		g_free(value);
	}
	return TRUE;
}

/* What is left of @value without the prefix or suffix @pattern matches,
 * the longest one or the shortest. */
static gchar *
strip_match(const gchar *value, const gchar *pattern, gboolean suffix,
            gboolean longest, gboolean characters)
{
	gsize length = strlen(value);
	gsize i;

	for (i = 0; i <= length; i++) {
		gsize size = longest ? length - i : i;
		g_autofree gchar *part = NULL;

		/* "?" is not the first half of a character */
		if (((guchar)value[suffix ? length - size : size] & 0xC0) == 0x80 && size > 0 &&
		    characters && g_utf8_validate(value, -1, NULL))
			continue;
		part = suffix ? g_strdup(value + length - size) : g_strndup(value, size);
		if (glob_match_substr(pattern, part))
			return suffix ? g_strndup(value, length - size) :
			                g_strdup(value + size);
	}
	return g_strdup(value);
}

/* ${x^pattern} and ${x,pattern}; an empty pattern matches any character. */
static gchar *
change_case(const gchar *value, const gchar *pattern, gboolean upper,
            gboolean all)
{
	gchar *changed = g_strdup(value);
	gchar *p;

	for (p = changed; *p != '\0' && (all || p == changed); p++) {
		gchar one[2] = { *p, '\0' };

		if (*pattern == '\0' || glob_match_substr(pattern, one))
			*p = upper ? g_ascii_toupper(*p) : g_ascii_tolower(*p);
	}
	return changed;
}

/* ${x/pattern/replacement}; @spec is what follows the first slash. */
static gchar *
replace_match(Expansion *x, const gchar *value, const gchar *spec)
{
	g_autofree gchar *source = NULL;
	g_autofree gchar *pattern = NULL;
	g_autofree gchar *replacement = NULL;
	gboolean global = *spec == '/';
	gchar anchor = 0;
	const gchar *slash;
	gchar *replaced;
	locale_t previous;

	if (global)
		spec++;
	/* '#' and '%' tie the match to the start or the end of the value */
	if (*spec == '#' || *spec == '%')
		anchor = *spec++;

	for (slash = spec; *slash != '\0' && *slash != '/';) {
		const gchar *end = bacon_scan_substitution(slash, FALSE);

		if (end != NULL)
			slash = end;
		else if (*slash == '\'' || *slash == '"')
			slash = bacon_scan_quoted(slash);
		else
			slash += *slash == '\\' && slash[1] != '\0' ? 2 : 1;
	}
	source = g_strndup(spec, (gsize)(slash - spec));
	pattern = bacon_cond_expand(x->parser, x->env, source, TRUE);
	replacement = bacon_cond_expand(x->parser, x->env,
	                                *slash == '/' ? slash + 1 : "", FALSE);
	previous = match_locale(counts_characters(x->env));
	replaced = glob_replace(value, pattern, replacement, global, anchor);
	uselocale(previous);
	return replaced;
}

/*
 * expand_braced:
 * @start: what follows the "${", which is not "#" or "!" before a name
 * @close: the "}"
 *
 * Returns: FALSE when it is a list without elements, which between two
 *   quotes of its own is no word at all
 */
static gboolean
expand_braced(Expansion *x, const gchar *start, const gchar *close)
{
	g_autofree gchar *source = g_strndup(start, (gsize)(close - start));
	g_autofree gchar *name = NULL;
	g_autoptr(GPtrArray) values = NULL;
	const gchar *op = parameter_end(source);
	const gchar *ifs = bacon_environment_get(x->env, "IFS");
	gboolean at;
	gboolean star;
	guint i;

	name = g_strndup(source, (gsize)(op - source));
	at = strcmp(name, "@") == 0 || g_str_has_suffix(name, "[@]");
	star = strcmp(name, "*") == 0 || g_str_has_suffix(name, "[*]");
	if (*name == '\0' || (*op != '\0' && strchr(":-+=?#%/^,", *op) == NULL)) {
		g_autofree gchar *whole = g_strdup_printf("${%s}", source);

		expansion_error(x, whole, "bad substitution", 1);
		return TRUE;
	}
	values = parameter_values(x, name, at || star);

	/* With a colon an empty value counts as none. */
	if (*op != '\0' && (strchr("-+=?", *op) != NULL ||
	                    (*op == ':' && op[1] != '\0' && strchr("-+=?", op[1]) != NULL))) {
		gboolean colon = *op == ':';
		const gchar *word = op + (colon ? 2 : 1);
		gchar action = word[-1];
		gboolean set;

		set = values->len > 0 &&
		      (!colon || values->len > 1 ||
		       *(const gchar *)g_ptr_array_index(values, 0) != '\0');
		if (action == '+') {
			if (set)
				add_word(x, word);
			return set || !at;
		}
		if (!set && action == '-') {
			add_word(x, word);
			return TRUE;
		}
		if (!set && action == '=') {
			g_autofree gchar *value = NULL;
			BaconParserPrivate *priv;

			if (at || star || !(g_ascii_isalpha(*name) || *name == '_')) {
				expansion_error(x, name, "cannot assign in this way", 1);
				return TRUE;
			}
			value = word_value(x, word);
			priv = bacon_parser_get_instance_private(x->parser);
			if (priv->shell == NULL || !bacon_shell_has_expansion_error(priv->shell))
				set_parameter(x->parser, x->env, name, value);
			add_value(x, value, -1);
			return TRUE;
		}
		if (!set) {
			g_autofree gchar *message = word_value(x, word);

			expansion_error(x, name, *message != '\0' ? message :
			                colon ? "parameter null or not set" :
			                "parameter not set", 127);
			return TRUE;
		}
	} else if (*op == ':') {
		if (!cut_values(x, values, op + 1, at || star, strlen(name) == 1 && (at || star)))
			return TRUE;
	} else {
		if (values->len == 0 && !at && !star) {
			BaconParserPrivate *priv = bacon_parser_get_instance_private(x->parser);

			if (priv->shell != NULL && *name != '!' &&
			    (bacon_shell_get_flags(priv->shell) & BACON_FLAG_NOUNSET))
				bacon_shell_report_unbound_variable(priv->shell, name);
		}
		if (*op != '\0' && *op != '/') {
			gboolean twice = op[1] == *op;
			gboolean characters = counts_characters(x->env);
			g_autofree gchar *pattern = NULL;
			locale_t previous;

			pattern = bacon_cond_expand(x->parser, x->env, op + (twice ? 2 : 1), TRUE);
			previous = match_locale(characters);
			for (i = 0; i < values->len; i++) {
				gchar *value = g_ptr_array_index(values, i);

				values->pdata[i] = *op == '#' || *op == '%' ?
					strip_match(value, pattern, *op == '%', twice, characters) :
					change_case(value, pattern, *op == '^', twice);
				g_free(value);
			}
			uselocale(previous);
		}
		for (i = 0; *op == '/' && i < values->len; i++) {
			gchar *value = g_ptr_array_index(values, i);

			values->pdata[i] = replace_match(x, value, op + 1);
			g_free(value);
		}
	}

	for (i = 0; i < values->len; i++) {
		if (i > 0)
			append_field_break(x->out, star && ifs != NULL && *ifs != '\0' ? *ifs : ' ',
			                   at && !x->assignment, x->quoted, x->protect,
			                   field_ifs(x->env, x->assignment));
		add_value(x, g_ptr_array_index(values, i), -1);
	}
	return !at || values->len > 0;
}

/* The names of the variables that start with @prefix, for ${!prefix*}. */
static void
add_names(Expansion *x, const gchar *prefix, gboolean fields)
{
	g_auto(GStrv) variables = bacon_environment_to_strv(x->env);
	g_autoptr(GPtrArray) names = g_ptr_array_new();
	guint i;

	for (i = 0; variables != NULL && variables[i] != NULL; i++) {
		gchar *equals = strchr(variables[i], '=');

		if (equals == NULL || !g_str_has_prefix(variables[i], prefix))
			continue;
		*equals = '\0';
		if (*parameter_end(variables[i]) == '\0')
			g_ptr_array_add(names, variables[i]);
	}
	g_ptr_array_sort_values(names, (GCompareFunc)strcmp);
	for (i = 0; i < names->len; i++) {
		if (i > 0)
			append_field_break(x->out, ' ', fields && !x->assignment, x->quoted,
			                   x->protect, field_ifs(x->env, x->assignment));
		add_value(x, g_ptr_array_index(names, i), -1);
	}
}

/*
 * expand_indirection:
 * @start: what follows the "${!"
 * @close: the "}"
 *
 * Returns: (nullable): the name found in the variable, with the operator
 *   that follows; NULL when that is all, or was an error
 */
static gchar *
expand_indirection(Expansion *x, const gchar *start, const gchar *close)
{
	const gchar *op = parameter_end(start);
	g_autofree gchar *name = g_strndup(start, (gsize)(op - start));
	g_autofree gchar *rest = g_strndup(op, (gsize)(close - op));
	const gchar *target;

	if (strcmp(rest, "*") == 0 || strcmp(rest, "@") == 0) {
		add_names(x, name, *rest == '@');
		return NULL;
	}
	target = get_parameter(x->parser, x->env, name);
	if (target == NULL || *target == '\0' || *parameter_end(target) != '\0') {
		expansion_error(x, target != NULL ? target : name, target != NULL ?
		                "invalid variable name" : "invalid indirect expansion", 1);
		return NULL;
	}
	return g_strconcat(target, rest, NULL);
}

static gchar *
expand_variables_internal(BaconParser      *self,
                              const gchar     *text,
							  BaconEnvironment *env,
							  gboolean protect)
{
    GString *result;
    const gchar *p;
    const gchar *end_ptr;
    gboolean in_single_quote;
    gboolean in_double_quote;
	g_autoptr(GArray) values = NULL;
	guint value_index = 0;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);
    g_return_val_if_fail(BACON_IS_ENVIRONMENT(env), NULL);

    /*
     * Fast path: if the line cannot expand, do not walk it character
     * by character building a GString.  `$` covers $VAR, ${}, $(),
     * $(( )), ` covers backticks, and <( / >( is process substitution
     * which this expander also rewrites.  A `$` or backtick inside
     * quotes still takes the slow path so quote tracking stays correct.
     */
    {
        const gchar *scan;

        scan = text;
        while (*scan != '\0') {
            if (*scan == '$' || *scan == '`')
                break;
            if ((*scan == '<' || *scan == '>') && scan[1] == '(')
                break;
            scan++;
        }
        if (*scan == '\0')
            return g_strdup(text);
    }

    p = text;
    end_ptr = text + strlen(text);
    result = g_string_sized_new((gsize)(end_ptr - text));
    in_single_quote = FALSE;
    in_double_quote = FALSE;
	if (protect)
		values = find_assignment_values(text);

    while (p < end_ptr) {
		gboolean in_assignment = FALSE;

		if (values != NULL) {
			while (value_index < values->len &&
			       p >= g_array_index(values, ValueRange, value_index).end)
				value_index++;
			in_assignment = value_index < values->len &&
			                p >= g_array_index(values, ValueRange, value_index).start;
		}

        /*
         * Quote state, tracked the way expand_tilde() and the history
         * expander in this same file already track it.  This function
         * tracked none, and it runs *before* tokenisation -- so $VAR,
         * $(...), $((...)), backticks and process substitution all fired
         * inside '...', where POSIX says nothing expands and where every
         * caller that hands untrusted data to a shell is relying on that.
         *
         * bacon is documented for use as $SHELL, so a tool that
         * carefully single-quoted a filename or a commit message and ran
         * it through `$SHELL -c` was handing over arbitrary command
         * execution.  bash prints the same line literally.
         *
         * Double quotes are deliberately not suppressed: expansion
         * inside "..." is correct, and only the single-quoted case is
         * the literal one.
         */
        if (*p == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        if (*p == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        if (in_single_quote) {
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        /* Preserve shell escapes until tokenization.  Skipping the escaped
         * byte also prevents quotes, backticks and process substitutions
         * in literal filenames from changing expansion state. */
        if (*p == '\\' && (p + 1) < end_ptr &&
            (!in_double_quote || strchr("$`\"\\\n", p[1]) != NULL)) {
            if (protect || p[1] != '$')
                g_string_append_c(result, *p);
            g_string_append_c(result, p[1]);
            p += 2;
            continue;
        }

        if (*p == '$') {
            p++;

            if (p >= end_ptr) {
                g_string_append_c(result, '$');
                break;
            }

            /* ${VAR} or ${VAR:-default} form */
            if (*p == '{') {
                const gchar *start;
                const gchar *close_brace;
                gchar *var_name;
                const gchar *value;

                p++;
                start = p;
                /* Find matching '}'; with quotes that do not balance, the
                 * first one that closes the nesting */
                {
                    const gchar *scan;
                    gint depth;

                    depth = 1;
                    close_brace = bacon_scan_substitution(p - 2,
                                                          in_double_quote);
                    if (close_brace != NULL)
                        close_brace--;
                    for (scan = p; close_brace == NULL && *scan != '\0'; scan++) {
                        if (*scan == '\\' && scan[1] != '\0') {
                            scan++;
                            continue;
                        }
                        if (*scan == '$' && scan[1] == '{') {
                            depth++;
                            scan++;
                            continue;
                        }
                        if (*scan == '}') {
                            depth--;
                            if (depth == 0) {
                                close_brace = scan;
                                break;
                            }
                        }
                    }
                }
                if (close_brace == NULL) {
                    /* Unterminated — pass through literally */
                    g_string_append(result, "${");
                    continue;
                }

                /* ${#}, ${#@} and ${#*} — number of positional parameters */
                if (*start == '#' &&
                    (close_brace == start + 1 ||
                     (close_brace == start + 2 && strchr("@*", start[1]) != NULL))) {
                    g_autofree gchar *nparams = NULL;

                    nparams = expand_variables_internal(self, "$#", env, FALSE);
                    g_string_append(result, nparams);
                    p = close_brace + 1;
                    continue;
                }

                /* ${#arr[@]} — array length */
                if (*start == '#') {
                    const gchar *bracket;

                    bracket = memchr(start + 1, '[',
                                     (gsize)(close_brace - start - 1));
                    if (bracket != NULL &&
                        close_brace > bracket + 1 &&
                        *(close_brace - 1) == ']')
                    {
                        gchar *aname;
                        gchar *subscript;
                        GPtrArray *arr;
                        GHashTable *assoc;

                        aname = g_strndup(start + 1,
                                          (gsize)(bracket - start - 1));
                        subscript = g_strndup(
                            bracket + 1,
                            (gsize)(close_brace - 1 - bracket - 1));

                        if (g_strcmp0(subscript, "@") == 0 ||
                            g_strcmp0(subscript, "*") == 0)
                        {
                            arr = bacon_environment_get_array(env, aname);
                            assoc = bacon_environment_get_assoc(env, aname);
                            if (arr != NULL) {
                                guint count = 0;
                                guint ai;

                                /* an element that was unset is NULL */
                                for (ai = 0; ai < arr->len; ai++)
                                    count += g_ptr_array_index(arr, ai) != NULL;
                                g_string_append_printf(result, "%u", count);
                            } else if (assoc != NULL) {
                                g_string_append_printf(
                                    result, "%u",
                                    g_hash_table_size(assoc));
                            } else {
                                g_string_append_c(result, '0');
                            }
                        } else {
                            /* ${#VAR} — scalar string length */
                            var_name = g_strndup(start + 1,
                                                 (gsize)(close_brace
                                                         - start - 1));
                            value = get_parameter(self, env, var_name);
                            g_string_append_printf(result, "%zu",
                                                   value != NULL ?
			                                       count_characters(value, env) : 0);
                            g_free(var_name);
                        }

                        g_free(aname);
                        g_free(subscript);
                        p = close_brace + 1;
                        continue;
                    }

                    /* ${#VAR} — plain string length */
                    var_name = g_strndup(start + 1,
                                         (gsize)(close_brace - start - 1));
                    value = get_parameter(self, env, var_name);
                    g_string_append_printf(result, "%zu",
			                       value != NULL ? count_characters(value, env) : 0);
                    g_free(var_name);
                    p = close_brace + 1;
                    continue;
                }

                /* ${!arr[@]} — array indices / associative keys */
                if (*start == '!' && close_brace > start + 1) {
                    const gchar *bracket;

                    bracket = memchr(start + 1, '[',
                                     (gsize)(close_brace - start - 1));
                    if (bracket != NULL &&
                        close_brace > bracket + 1 &&
                        *(close_brace - 1) == ']')
                    {
                        gchar *aname;
                        gchar *subscript;
                        GPtrArray *arr;
                        GHashTable *assoc;

                        aname = g_strndup(start + 1,
                                          (gsize)(bracket - start - 1));
                        subscript = g_strndup(
                            bracket + 1,
                            (gsize)(close_brace - 1 - bracket - 1));

                        if (g_strcmp0(subscript, "@") == 0 ||
                            g_strcmp0(subscript, "*") == 0)
                        {
                            arr = bacon_environment_get_array(env, aname);
                            assoc = bacon_environment_get_assoc(env, aname);
                            if (arr != NULL) {
                                guint ai;

                                gboolean first = TRUE;

                                for (ai = 0; ai < arr->len; ai++) {
                                    if (g_ptr_array_index(arr, ai) == NULL)
                                        continue;
                                    if (!first)
										append_field_break(result, ' ', *subscript == '@' && !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
                                    g_string_append_printf(result, "%u",
                                                           ai);
                                    first = FALSE;
                                }
                            } else if (assoc != NULL) {
                                GHashTableIter hi;
                                gpointer hk;
                                gboolean first;

                                first = TRUE;
                                g_hash_table_iter_init(&hi, assoc);
                                while (g_hash_table_iter_next(&hi,
                                                              &hk, NULL))
                                {
                                    if (!first)
										append_field_break(result, ' ', *subscript == '@' && !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
									append_expansion(result, (const gchar *)hk, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                    first = FALSE;
                                }
                            }
                        }

                        g_free(aname);
                        g_free(subscript);
                        p = close_brace + 1;
                        continue;
                    }

				}

				{
					Expansion x = { NULL, NULL, NULL, FALSE, FALSE, FALSE };
					g_autofree gchar *named = NULL;
					gboolean word = TRUE;

					x.parser = self;
					x.env = env;
					x.out = result;
					x.quoted = in_double_quote;
					x.protect = protect;
					x.assignment = in_assignment;

					/* ${!var}: the parameter that @var names, with the
					 * operator that follows, if any */
					if (*start == '!' && close_brace > start + 1 &&
					    parameter_end(start + 1) > start + 1)
						named = expand_indirection(&x, start + 1, close_brace);
					if (named != NULL)
						word = expand_braced(&x, named, named + strlen(named));
					else if (*start != '!' || close_brace == start + 1 ||
					         parameter_end(start + 1) == start + 1)
						word = expand_braced(&x, start, close_brace);

					/* As for "$@": no elements, no word. */
					if (!word && protect && in_double_quote &&
					    is_lone_quoted_word(text, start - 2, close_brace + 1)) {
						g_string_truncate(result, result->len - 1);
						in_double_quote = FALSE;
						close_brace++;
					}
				}

                p = close_brace + 1;
                continue;
            }

            /* $((expr)) — arithmetic expansion (must check before $() ) */
            if (*p == '(' && *(p + 1) == '(') {
                const gchar *expr_start;
                const gchar *scan;
                gint depth;
                gchar *expr;
                gchar *val_str;

                p += 2;  /* skip past (( */
                expr_start = p;

                /*
                 * Scan for the closing )).  Track nested
                 * parentheses within the expression so that
                 * $((1+(2*3))) correctly finds the outer )).
                 */
                depth = 0;
                scan = NULL;
                while (*p != '\0') {
                    if (*p == '(') {
                        depth++;
                    } else if (*p == ')') {
                        if (depth > 0) {
                            depth--;
                        } else if (*(p + 1) == ')') {
                            /* Found the closing )) */
                            scan = p;
                            break;
                        }
                    }
                    p++;
                }

                if (scan != NULL) {
                    expr = g_strndup(expr_start,
                                     (gsize)(scan - expr_start));
                    p = scan + 2;  /* skip past )) */
                } else {
                    /* Unterminated $(( — take what we have */
                    expr = g_strndup(expr_start,
                                     (gsize)(p - expr_start));
                }

                val_str = arith_evaluate(self, expr, env);
                g_string_append(result, val_str);
                g_free(val_str);
                g_free(expr);
                continue;
            }

            /* $(command) — command substitution */
            if (*p == '(') {
                const gchar *start;
                gint depth;
                gchar *cmd;
                gchar *output;

                p++;
                start = p;
				/* An unterminated one is taken up to the end. */
				depth = 1;
				if (bacon_scan_paren(p) != NULL) {
					p = bacon_scan_paren(p);
					depth = 0;
				}

                while (p < end_ptr && depth > 0) {
                    if (*p == '(')
                        depth++;
                    else if (*p == ')')
                        depth--;
                    if (depth > 0)
                        p++;
                }

                cmd = g_strndup(start, (gsize)(p - start));
                if (p < end_ptr)
                    p++;  /* skip closing ) */

                /* Execute in the current shell context so functions,
                 * aliases, builtins, and variables are visible. */
                output = run_cmdsub_in_shell(self, cmd);

				append_expansion(result, output, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                g_free(output);
                g_free(cmd);
                continue;
            }

            /* $? — last exit code */
            if (*p == '?') {
                BaconParserPrivate *pp;

                pp = bacon_parser_get_instance_private(self);
                if (pp->shell != NULL)
                    g_string_append_printf(result, "%d",
                        bacon_shell_get_last_exit_code(pp->shell));
                else
                    g_string_append_c(result, '0');
                p++;
                continue;
            }

            /* $$ — PID */
            if (*p == '$') {
                g_string_append_printf(result, "%d", (int)getpid());
                p++;
                continue;
            }

            /* $! — last background PID */
            if (*p == '!') {
                const gchar *bg_pid;

                bg_pid = bacon_environment_get(env, "!");
                if (bg_pid != NULL)
					append_expansion(result, bg_pid, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                p++;
                continue;
            }

            /* $# — number of positional parameters */
            if (*p == '#') {
                guint nparams;
                guint pi;

                nparams = 0;
                for (pi = 1; ; pi++) {
                    gchar key[16];

                    g_snprintf(key, sizeof(key), "%u", pi);
                    if (bacon_environment_get(env, key) == NULL)
                        break;
                    nparams++;
                }
                g_string_append_printf(result, "%u", nparams);
                p++;
                continue;
            }

			/* Quoted $@ preserves one word per positional parameter. */
            if (*p == '@') {
                guint pi;
                gboolean first;

                first = TRUE;
                for (pi = 1; ; pi++) {
                    gchar key[16];
                    const gchar *value;

                    g_snprintf(key, sizeof(key), "%u", pi);
                    value = bacon_environment_get(env, key);
                    if (value == NULL)
                        break;
                    if (!first)
						append_field_break(result, ' ', !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
					append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                    first = FALSE;
                }
				/* A standalone "$@" with no parameters produces zero
				 * words. Remove only that pair of quotes; adjoining
				 * literal text still constitutes a word. */
				if (first && protect && in_double_quote &&
					is_lone_quoted_word(text, p - 1, p + 1)) {
					g_string_truncate(result, result->len - 1);
					in_double_quote = FALSE;
					p++;
				}
                p++;
                continue;
            }

            /* $* — all positional parameters (joined by first char of IFS) */
            if (*p == '*') {
                const gchar *ifs;
                gchar sep;
                guint pi;
                gboolean first;

                ifs = bacon_environment_get(env, "IFS");
                sep = (ifs != NULL && ifs[0] != '\0') ? ifs[0] : ' ';
                first = TRUE;
                for (pi = 1; ; pi++) {
                    gchar key[16];
                    const gchar *value;

                    g_snprintf(key, sizeof(key), "%u", pi);
                    value = bacon_environment_get(env, key);
                    if (value == NULL)
                        break;
                    if (!first)
						append_field_break(result, sep, FALSE, in_double_quote, protect, field_ifs(env, in_assignment));
					append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                    first = FALSE;
                }
                p++;
                continue;
            }

            /* $- — current option flags */
            if (*p == '-') {
                BaconParserPrivate *pp;

                pp = bacon_parser_get_instance_private(self);
                if (pp->shell != NULL) {
                    BaconFlags fl;

                    fl = bacon_shell_get_flags(pp->shell);
                    if (fl & BACON_FLAG_ERREXIT)
                        g_string_append_c(result, 'e');
                    if (fl & BACON_FLAG_NOUNSET)
                        g_string_append_c(result, 'u');
                    if (fl & BACON_FLAG_XTRACE)
                        g_string_append_c(result, 'x');
                    if (fl & BACON_FLAG_VERBOSE)
                        g_string_append_c(result, 'v');
                    if (fl & BACON_FLAG_ALLEXPORT)
                        g_string_append_c(result, 'a');
                    if (fl & BACON_FLAG_MONITOR)
                        g_string_append_c(result, 'm');
                    if (fl & BACON_FLAG_NOCLOBBER)
                        g_string_append_c(result, 'C');
                    if (fl & BACON_FLAG_NOGLOB)
                        g_string_append_c(result, 'f');
                    if (fl & BACON_FLAG_HASHALL)
                        g_string_append_c(result, 'h');
                    if (fl & BACON_FLAG_HISTEXPAND)
                        g_string_append_c(result, 'H');
                    if (fl & BACON_FLAG_INTERACTIVE)
                        g_string_append_c(result, 'i');
                }
                p++;
                continue;
            }

            /* $_ — last argument of previous command */
            if (*p == '_' && !g_ascii_isalnum(p[1]) && p[1] != '_') {
                const gchar *value;

                value = bacon_environment_get(env, "_");
                if (value != NULL)
					append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                p++;
                continue;
            }

            /* $N — positional parameter (single digit 0-9) */
            if (g_ascii_isdigit(*p)) {
                gchar key[2];
                const gchar *value;

                key[0] = *p;
                key[1] = '\0';
                value = bacon_environment_get(env, key);
                if (value != NULL)
					append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                p++;
                continue;
            }

            /* $VAR — plain variable reference */
            if (g_ascii_isalpha(*p) || *p == '_') {
                const gchar *start;
                gchar *var_name;
                const gchar *value;

                start = p;
                while (p < end_ptr &&
                       (g_ascii_isalnum(*p) || *p == '_')) {
                    p++;
                }

                var_name = g_strndup(start, (gsize)(p - start));
                value = get_parameter(self, env, var_name);
                if (value != NULL) {
					append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                } else {
                    /*
                     * set -u (nounset).  The flag was tracked and shown
                     * in $-, but nothing ever enforced it: an unset
                     * variable expanded to empty exactly as without it.
                     */
                    BaconParserPrivate *npp;

                    npp = bacon_parser_get_instance_private(self);
                    if (npp->shell != NULL &&
                        (bacon_shell_get_flags(npp->shell)
                         & BACON_FLAG_NOUNSET))
                        bacon_shell_report_unbound_variable(npp->shell,
                                                            var_name);
                }
                g_free(var_name);
                continue;
            }

            /* Unrecognised $ — pass through */
            g_string_append_c(result, '$');
            continue;
        }

        /* `command` — backtick command substitution.
         * Same in-shell evaluation path as $(...) above, so functions,
         * aliases, builtins, and variables remain visible. */
        if (*p == '`') {
			g_autoptr(GString) command = g_string_new(NULL);
            gchar *output;

			/* The command has these backslashes taken off once more than
			 * one in $( ). */
            p++;
            while (p < end_ptr && *p != '`') {
				if (*p == '\\' && (p + 1) < end_ptr &&
				    (strchr("`$\\", p[1]) != NULL ||
				     (in_double_quote && p[1] == '"')))
					p++;
				g_string_append_c(command, *p);
                p++;
            }
            if (p < end_ptr)
                p++;  /* skip closing ` */

            output = run_cmdsub_in_shell(self, command->str);
			append_expansion(result, output, -1, in_double_quote, protect, field_ifs(env, in_assignment));
            g_free(output);
            continue;
        }

        /* <(command) or >(command) — process substitution */
        if ((*p == '<' || *p == '>') && (p + 1) < end_ptr &&
            *(p + 1) == '(')
        {
            gboolean is_input;
            const gchar *start;
            gint depth;
            gchar *cmd;
            int pipefd[2];
            pid_t pid;

            is_input = (*p == '<');
            p += 2;  /* skip <( or >( */
            start = p;
            depth = 1;
			if (bacon_scan_paren(p) != NULL) {
				p = bacon_scan_paren(p);
				depth = 0;
			}

            /* Find matching close paren, handling nesting */
            while (p < end_ptr && depth > 0) {
                if (*p == '(')
                    depth++;
                else if (*p == ')')
                    depth--;
                if (depth > 0)
                    p++;
            }

            cmd = g_strndup(start, (gsize)(p - start));
            if (p < end_ptr)
                p++;  /* skip closing ) */

            if (!bacon_child_pipe(pipefd)) {
                g_printerr("bacon: pipe() failed: %s\n",
                           g_strerror(errno));
                g_free(cmd);
                continue;
            }

            {
                BaconParserPrivate *pp = bacon_parser_get_instance_private(self);

                /* <(cmd) writes to the pipe and >(cmd) reads from it. */
                pid = pp->shell != NULL ?
                      bacon_shell_start_script(pp->shell, cmd, BACON_FLAG_NONE,
                                               is_input ? -1 : pipefd[0],
                                               is_input ? pipefd[1] : -1,
                                               is_input ? pipefd[0] : pipefd[1]) :
                      fork();
            }
            if (pid < 0) {
                g_printerr("bacon: fork() failed: %s\n",
                           g_strerror(errno));
                close(pipefd[0]);
                close(pipefd[1]);
                g_free(cmd);
                continue;
            }

            if (pid == 0) {
                /* No attached shell: /bin/sh. */
                dup2(is_input ? pipefd[1] : pipefd[0],
                     is_input ? STDOUT_FILENO : STDIN_FILENO);
                signal(SIGPIPE, SIG_DFL);
                execl("/bin/sh", "/bin/sh", "-c", cmd, (char *)NULL);
                _exit(127);
            }

            /* The program that is given the name /dev/fd/N opens it. */
            fcntl(pipefd[is_input ? 0 : 1], F_SETFD, 0);

            /* Parent process */
            if (is_input) {
                /* <(cmd): parent reads from pipefd[0] */
                close(pipefd[1]);
                g_string_append_printf(result, "/dev/fd/%d",
                                       pipefd[0]);
            } else {
                /* >(cmd): parent writes to pipefd[1] */
                close(pipefd[0]);
                g_string_append_printf(result, "/dev/fd/%d",
                                       pipefd[1]);
            }

            g_free(cmd);
            continue;
        }

        /* Regular character */
        g_string_append_c(result, *p);
        p++;
    }

    return g_string_free(result, FALSE);
}

/* ---- Tilde expansion ---- */

gchar *
bacon_parser_expand_variables(BaconParser *self, const gchar *text,
							  BaconEnvironment *env)
{
	return expand_variables_internal(self, text, env, FALSE);
}

gchar *
bacon_parser_expand_shell_words(BaconParser *self, const gchar *text,
								BaconEnvironment *env)
{
	return expand_variables_internal(self, text, env, TRUE);
}

/* What "~" stands for; HOME may have been set by the script. */
const gchar *
bacon_parser_get_home(BaconParser *self)
{
	BaconParserPrivate *priv = bacon_parser_get_instance_private(self);
	const gchar *home = NULL;

	if (priv->shell != NULL)
		home = bacon_environment_get(bacon_shell_get_environment(priv->shell), "HOME");
	return home != NULL ? home : g_get_home_dir();
}

gchar *
bacon_parser_expand_tilde(BaconParser  *self,
                          const gchar *text)
{
    const gchar *home;
	g_autofree gchar *quoted = NULL;
    GString *result;
    const gchar *p;
    gboolean in_single_quote;
    gboolean in_double_quote;
	const gchar *value = NULL; /* of the assignment p is in */

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

	home = bacon_parser_get_home(self);
	if (home == NULL)
		return g_strdup(text);

    /* Fast path: no tilde anywhere */
	if (strchr(text, '~') == NULL)
		return g_strdup(text);

	/* It becomes a part of the source.  It is a value there: a blank, a
	 * "$" or a ";" in it is a character, and an empty one is a word. */
	if (*home == '\0' ||
	    home[strspn(home, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "/._-+,@%")] != '\0') {
		gchar **parts = g_strsplit(home, "'", -1);
		g_autofree gchar *joined = g_strjoinv("'\\''", parts);

		g_strfreev(parts);
		quoted = g_strconcat("'", joined, "'", NULL);
		home = quoted;
	}

    result = g_string_sized_new(strlen(text));
    p = text;
    in_single_quote = FALSE;
    in_double_quote = FALSE;

    while (*p != '\0') {
		/* A substitution's command is expanded when it runs. */
		const gchar *subst = in_single_quote ? NULL :
			bacon_scan_substitution(p, in_double_quote);

		if (subst != NULL) {
			g_string_append_len(result, p, (gssize)(subst - p));
			p = subst;
			continue;
		}

        /* Track quoting state */
        if (*p == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }
        if (*p == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        /* Backslash escape — copy next char literally */
        if (*p == '\\' && !in_single_quote && p[1] != '\0') {
            g_string_append_c(result, *p);
            p++;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

		if (!in_single_quote && !in_double_quote) {
			gboolean starts = p == text || strchr(" \t\n;|&()<>", p[-1]) != NULL;

			/* A word that reads NAME=value is an assignment wherever it
			 * stands: `x=~/a`, `export x=~/a` and `make x=~/a`. */
			if (starts)
				value = bacon_scan_assignment(p);

			/* In its value one may follow a colon too, as in PATH. */
			if (*p == '~' && (starts || (value != NULL && p >= value &&
			                             (p == value || p[-1] == ':'))) &&
			    (p[1] == '\0' || strchr("/: \t\n;|&()<>", p[1]) != NULL)) {
				g_string_append(result, home);
				p++;
				continue;
			}
		}

        g_string_append_c(result, *p);
        p++;
    }

    return g_string_free(result, FALSE);
}

/* ---- Brace expansion ---- */

/**
 * expand_brace_seq:
 * @start: sequence start value
 * @end_val: sequence end value
 * @incr: increment (can be negative)
 *
 * Generates a sequence expansion {start..end[..incr]}.
 * Returns: (transfer full): a #GPtrArray of strings
 */
static GPtrArray *
expand_brace_seq(glong start,
                 glong end_val,
                 glong incr)
{
    GPtrArray *items;
    glong i;

    items = g_ptr_array_new_with_free_func(g_free);

    if (incr == 0)
        incr = (start <= end_val) ? 1 : -1;

    if (incr > 0) {
        for (i = start; i <= end_val; i += incr)
            g_ptr_array_add(items, g_strdup_printf("%ld", i));
    } else {
        for (i = start; i >= end_val; i += incr)
            g_ptr_array_add(items, g_strdup_printf("%ld", i));
    }

    return items;
}

/**
 * expand_brace_char_seq:
 *
 * Generates a character sequence expansion {a..z[..incr]}.
 */
static GPtrArray *
expand_brace_char_seq(gchar start,
                      gchar end_val,
                      gint  incr)
{
    GPtrArray *items;
    gchar c;

    items = g_ptr_array_new_with_free_func(g_free);

    if (incr == 0)
        incr = (start <= end_val) ? 1 : -1;

    if (incr > 0) {
        for (c = start; c <= end_val; c = (gchar)(c + incr))
            g_ptr_array_add(items, g_strdup_printf("%c", c));
    } else {
        for (c = start; c >= end_val; c = (gchar)(c + incr))
            g_ptr_array_add(items, g_strdup_printf("%c", c));
    }

    return items;
}

/**
 * find_matching_brace:
 *
 * Finds the matching closing brace, respecting nesting.
 */
static const gchar *
find_matching_brace(const gchar *p,
                    const gchar *end)
{
    gint depth;

    depth = 1;
    while (p < end && depth > 0) {
        if (*p == '{')
            depth++;
        else if (*p == '}')
            depth--;
        if (depth > 0)
            p++;
    }

    return (depth == 0) ? p : NULL;
}

/**
 * split_brace_items:
 *
 * Splits a brace body on commas, respecting nested braces.
 */
static GPtrArray *
split_brace_items(const gchar *start,
                  const gchar *end)
{
    GPtrArray *items;
    const gchar *p;
    const gchar *item_start;
    gint depth;

    items = g_ptr_array_new_with_free_func(g_free);
    p = start;
    item_start = start;
    depth = 0;

    while (p < end) {
        if (*p == '{') {
            depth++;
        } else if (*p == '}') {
            depth--;
        } else if (*p == ',' && depth == 0) {
            g_ptr_array_add(items,
                            g_strndup(item_start, (gsize)(p - item_start)));
            item_start = p + 1;
        }
        p++;
    }

    g_ptr_array_add(items,
                    g_strndup(item_start, (gsize)(end - item_start)));

    return items;
}

gchar *
bacon_parser_expand_braces(BaconParser  *self,
                           const gchar *text)
{
    GString *result;
    const gchar *p;
    const gchar *end;
    gboolean in_single_quote;
    gboolean in_double_quote;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    /* Quick check: no braces? */
    if (strchr(text, '{') == NULL)
        return g_strdup(text);

    p = text;
    end = text + strlen(text);
    result = g_string_sized_new((gsize)(end - text));
    in_single_quote = FALSE;
    in_double_quote = FALSE;

    while (p < end) {
		/* A substitution's command is expanded when it runs. */
		const gchar *subst = in_single_quote ? NULL :
			bacon_scan_substitution(p, in_double_quote);

		if (subst != NULL) {
			g_string_append_len(result, p, (gssize)(subst - p));
			p = subst;
			continue;
		}

        /* Escaped braces and quotes are literal through this pass. */
        if (*p == '\\' && !in_single_quote && p + 1 < end) {
            g_string_append_len(result, p, 2);
            p += 2;
            continue;
        }

        /*
         * Quote state, tracked the way bacon_parser_expand_variables()
         * and expand_tilde() already track it.  This expander tracked
         * none, so '{a,b,c}' was split into three words and a
         * single-quoted awk program or JSON literal --- '{printf "%s",
         * $1}', '[{"name":"a"}]' --- arrived at the command mangled.
         *
         * Unlike variable expansion, brace expansion is suppressed
         * inside "..." as well: bash prints both "{a,b}" and '{a,b}'
         * literally, and only expands an unquoted {a,b}.  That is why
         * this function suppresses on either quote while
         * expand_variables() deliberately keeps expanding inside "...".
         */
        if (*p == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        if (*p == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        if (in_single_quote || in_double_quote) {
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        if (*p == '{') {
            const gchar *close;
            const gchar *brace_start;
            const gchar *prefix_start;
            gchar *prefix;
            gchar *suffix_str;

            close = find_matching_brace(p + 1, end);
            if (close == NULL) {
                g_string_append_c(result, *p);
                p++;
                continue;
            }

            brace_start = p + 1;

            /* Extract prefix (everything in result so far for this word) */
            {
                glong rs;

                rs = (glong)result->len - 1;
                while (rs >= 0 && result->str[rs] != ' ' &&
                       result->str[rs] != '\t')
                    rs--;
                prefix_start = result->str + rs + 1;
                prefix = g_strdup(prefix_start);
                g_string_truncate(result,
                                  (gsize)(prefix_start - result->str));
            }

            /* Extract suffix after close brace */
            {
                const gchar *suf;

                suf = close + 1;
                {
                    const gchar *suf_end;

                    suf_end = suf;
                    while (suf_end < end && *suf_end != ' ' &&
                           *suf_end != '\t')
                        suf_end++;
                    suffix_str = g_strndup(suf, (gsize)(suf_end - suf));
                    p = suf_end;
                }
            }

            /* Check for sequence: {start..end[..incr]} */
            {
                const gchar *dots;

                dots = strstr(brace_start, "..");
                if (dots != NULL && dots < close) {
                    gchar *first_s;
                    const gchar *dots2;

                    first_s = g_strndup(brace_start,
                                        (gsize)(dots - brace_start));
                    dots2 = strstr(dots + 2, "..");

                    /* Character sequence: {a..z} */
                    if (strlen(first_s) == 1 && g_ascii_isalpha(first_s[0])) {
                        gchar end_c;
                        gint incr_val = 0;

                        if (dots2 != NULL && dots2 < close) {
                            gchar *ec;

                            ec = g_strndup(dots + 2,
                                           (gsize)(dots2 - dots - 2));
                            end_c = ec[0];
                            incr_val = atoi(dots2 + 2);
                            g_free(ec);
                        } else {
                            gchar *ec;

                            ec = g_strndup(dots + 2,
                                           (gsize)(close - dots - 2));
                            end_c = ec[0];
                            g_free(ec);
                        }

                        if (g_ascii_isalpha(end_c)) {
                            GPtrArray *items;
                            guint ii;

                            items = expand_brace_char_seq(first_s[0],
                                                          end_c, incr_val);
                            for (ii = 0; ii < items->len; ii++) {
                                if (ii > 0)
                                    g_string_append_c(result, ' ');
                                g_string_append(result, prefix);
                                g_string_append(result,
                                    g_ptr_array_index(items, ii));
                                g_string_append(result, suffix_str);
                            }
                            g_ptr_array_unref(items);
                            g_free(prefix);
                            g_free(suffix_str);
                            g_free(first_s);
                            continue;
                        }
                    }

                    /* Numeric sequence: {1..10} */
                    {
                        gchar *endptr;
                        glong start_val;

                        start_val = strtol(first_s, &endptr, 10);
                        if (*endptr == '\0') {
                            glong end_val2;
                            glong incr2 = 0;

                            if (dots2 != NULL && dots2 < close) {
                                gchar *ev;

                                ev = g_strndup(dots + 2,
                                               (gsize)(dots2 - dots - 2));
                                end_val2 = strtol(ev, NULL, 10);
                                {
                                    gchar *iv;

                                    iv = g_strndup(dots2 + 2,
                                                   (gsize)(close - dots2 - 2));
                                    incr2 = strtol(iv, NULL, 10);
                                    g_free(iv);
                                }
                                g_free(ev);
                            } else {
                                gchar *ev;

                                ev = g_strndup(dots + 2,
                                               (gsize)(close - dots - 2));
                                end_val2 = strtol(ev, NULL, 10);
                                g_free(ev);
                            }

                            {
                                GPtrArray *items;
                                guint ii;

                                items = expand_brace_seq(start_val, end_val2,
                                                          incr2);
                                for (ii = 0; ii < items->len; ii++) {
                                    if (ii > 0)
                                        g_string_append_c(result, ' ');
                                    g_string_append(result, prefix);
                                    g_string_append(result,
                                        g_ptr_array_index(items, ii));
                                    g_string_append(result, suffix_str);
                                }
                                g_ptr_array_unref(items);
                            }
                            g_free(prefix);
                            g_free(suffix_str);
                            g_free(first_s);
                            continue;
                        }
                    }
                    g_free(first_s);
                }
            }

            /* Comma-separated: {a,b,c} */
            {
                GPtrArray *items;

                items = split_brace_items(brace_start, close);
                if (items->len > 1) {
                    guint ii;

                    for (ii = 0; ii < items->len; ii++) {
                        if (ii > 0)
                            g_string_append_c(result, ' ');
                        g_string_append(result, prefix);
                        g_string_append(result,
                            g_ptr_array_index(items, ii));
                        g_string_append(result, suffix_str);
                    }
                } else {
                    /* Single item — no expansion */
                    g_string_append(result, prefix);
                    g_string_append_c(result, '{');
                    g_string_append(result, g_ptr_array_index(items, 0));
                    g_string_append_c(result, '}');
                    g_string_append(result, suffix_str);
                }
                g_ptr_array_unref(items);
            }

            g_free(prefix);
            g_free(suffix_str);
            continue;
        }

        g_string_append_c(result, *p);
        p++;
    }

    return g_string_free(result, FALSE);
}

/* ---- History expansion ---- */

gchar *
bacon_parser_expand_history(BaconParser  *self,
                            const gchar *text,
                            BaconHistory *history)
{
    GString *result;
    const gchar *p;
    const gchar *end;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    if (text[0] == '\0' || strchr(text, '!') == NULL)
        return g_strdup(text);

    p = text;
    end = text + strlen(text);
    result = g_string_sized_new((gsize)(end - text));

    while (p < end) {
        /* Skip escaped ! */
        if (*p == '\\' && (p + 1) < end && *(p + 1) == '!') {
            g_string_append_c(result, '!');
            p += 2;
            continue;
        }

        /* Skip ! inside single quotes */
        if (*p == '\'') {
            g_string_append_c(result, *p);
            p++;
            while (p < end && *p != '\'') {
                g_string_append_c(result, *p);
                p++;
            }
            if (p < end) {
                g_string_append_c(result, *p);
                p++;
            }
            continue;
        }

        if (*p != '!') {
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        /* That of $!, ${!name} and [!a-z] belongs to them. */
        if (p > text &&
            (p[-1] == '$' || (p[-1] == '{' && p - text > 1 && p[-2] == '$') ||
             (p[-1] == '[' && strchr(p, ']') != NULL))) {
            g_string_append_c(result, *p);
            p++;
            continue;
        }

        /* ! at this point */
        p++;
        if (p >= end) {
            g_string_append_c(result, '!');
            break;
        }

        if (*p == '!') {
            /* !! — last command */
            guint hlen;

            hlen = bacon_history_get_length(history);
            if (hlen > 0) {
                const gchar *last;

                last = bacon_history_get(history, hlen - 1);
                if (last != NULL)
                    g_string_append(result, last);
            }
            p++;
        } else if (*p == '$') {
            /* !$ — last argument of last command */
            guint hlen;

            hlen = bacon_history_get_length(history);
            if (hlen > 0) {
                const gchar *last;

                last = bacon_history_get(history, hlen - 1);
                if (last != NULL) {
                    const gchar *sp;

                    sp = strrchr(last, ' ');
                    if (sp != NULL)
                        g_string_append(result, sp + 1);
                    else
                        g_string_append(result, last);
                }
            }
            p++;
        } else if (*p == '^') {
            /* !^ — first argument of last command */
            guint hlen;

            hlen = bacon_history_get_length(history);
            if (hlen > 0) {
                const gchar *last;

                last = bacon_history_get(history, hlen - 1);
                if (last != NULL) {
                    const gchar *sp;

                    sp = strchr(last, ' ');
                    if (sp != NULL) {
                        const gchar *arg_start;
                        const gchar *arg_end;

                        arg_start = sp + 1;
                        while (*arg_start == ' ') arg_start++;
                        arg_end = strchr(arg_start, ' ');
                        if (arg_end != NULL)
                            g_string_append_len(result, arg_start,
                                                (gssize)(arg_end - arg_start));
                        else
                            g_string_append(result, arg_start);
                    }
                }
            }
            p++;
        } else if (*p == '*') {
            /* !* — all arguments of last command */
            guint hlen;

            hlen = bacon_history_get_length(history);
            if (hlen > 0) {
                const gchar *last;

                last = bacon_history_get(history, hlen - 1);
                if (last != NULL) {
                    const gchar *sp;

                    sp = strchr(last, ' ');
                    if (sp != NULL) {
                        while (*sp == ' ') sp++;
                        g_string_append(result, sp);
                    }
                }
            }
            p++;
        } else if (*p == '-' || g_ascii_isdigit(*p)) {
            /* !N or !-N — history by number */
            gchar *endptr;
            glong n;

            n = strtol(p, &endptr, 10);
            if (endptr > p) {
                guint hlen;

                hlen = bacon_history_get_length(history);
                if (hlen > 0) {
                    guint idx;
                    const gchar *entry;

                    if (n >= 0)
                        idx = (guint)n;
                    else
                        idx = (guint)((glong)hlen + n);
                    entry = bacon_history_get(history, idx);
                    if (entry != NULL)
                        g_string_append(result, entry);
                }
                p = endptr;
            } else {
                g_string_append_c(result, '!');
            }
        } else if (g_ascii_isalpha(*p)) {
            /* !string — most recent command starting with string */
            const gchar *start_s;
            gchar *pfx;
            GPtrArray *matches;

            start_s = p;
            while (p < end && g_ascii_isalnum(*p))
                p++;
            pfx = g_strndup(start_s, (gsize)(p - start_s));
            matches = bacon_history_search_prefix(history, pfx);
            if (matches != NULL) {
                if (matches->len > 0)
                    g_string_append(result,
                                    g_ptr_array_index(matches, 0));
                else
                    g_string_append_printf(result, "!%s", pfx);
                g_ptr_array_unref(matches);
            }
            g_free(pfx);
        } else {
            /* Not a history expansion */
            g_string_append_c(result, '!');
        }
    }

    return g_string_free(result, FALSE);
}

/* ---- Glob expansion ---- */

GPtrArray *
bacon_parser_expand_glob(BaconParser  *self,
                         const gchar *pattern)
{
    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(pattern != NULL, NULL);

    return bacon_glob_expand(pattern);
}

/* ---- Full parser ---- */

/**
 * is_redirect_token:
 * @type: a #BaconTokenType
 *
 * Returns %TRUE if @type is a redirection operator.
 */
static gboolean
is_redirect_token(BaconTokenType type)
{
    return (type == BACON_TOKEN_REDIRECT_IN ||
            type == BACON_TOKEN_REDIRECT_OUT ||
            type == BACON_TOKEN_REDIRECT_APPEND ||
            type == BACON_TOKEN_REDIRECT_ERR ||
            type == BACON_TOKEN_REDIRECT_BOTH ||
            type == BACON_TOKEN_REDIRECT_BOTH_APPEND ||
            type == BACON_TOKEN_HEREDOC ||
            type == BACON_TOKEN_HERESTRING);
}

/**
 * redirect_mode_from_token:
 * @token: a #BaconToken
 *
 * Converts a redirection token to its #BaconRedirectionMode.
 */
static BaconRedirectionMode
redirect_mode_from_token(const BaconToken *token)
{
    const gchar *text;

    text = token->text;

    if (token->type == BACON_TOKEN_REDIRECT_IN)
        return BACON_REDIR_INPUT;
    if (token->type == BACON_TOKEN_REDIRECT_OUT)
        return BACON_REDIR_OUTPUT;
    if (token->type == BACON_TOKEN_REDIRECT_APPEND)
        return BACON_REDIR_APPEND;
    if (token->type == BACON_TOKEN_HEREDOC)
        return BACON_REDIR_HEREDOC;
    if (token->type == BACON_TOKEN_HERESTRING)
        return BACON_REDIR_HERESTRING;
    if (token->type == BACON_TOKEN_REDIRECT_ERR) {
        if (g_str_has_suffix(text, ">>"))
            return BACON_REDIR_ERR_APPEND;
        return BACON_REDIR_ERR_OUTPUT;
    }
    if (token->type == BACON_TOKEN_REDIRECT_BOTH)
        return BACON_REDIR_OUTPUT;
    if (token->type == BACON_TOKEN_REDIRECT_BOTH_APPEND)
        return BACON_REDIR_APPEND;

    return BACON_REDIR_OUTPUT;
}

/**
 * redirect_fd_from_token:
 * @token: a #BaconToken
 *
 * Returns the default file descriptor for a redirection token.
 */
static gint
redirect_fd_from_token(const BaconToken *token)
{
	if (g_ascii_isdigit(token->text[0])) {
		gint64 fd = g_ascii_strtoll(token->text, NULL, 10);
		return fd <= G_MAXINT ? (gint)fd : -1;
	}
    if (token->type == BACON_TOKEN_REDIRECT_IN ||
        token->type == BACON_TOKEN_HEREDOC ||
        token->type == BACON_TOKEN_HERESTRING)
        return 0;
    if (token->type == BACON_TOKEN_REDIRECT_ERR)
        return 2;
    return 1;
}

GPtrArray *
bacon_parser_parse(BaconParser   *self,
                   const gchar  *text,
                   GError      **error)
{
    GPtrArray *tokens;
    GPtrArray *pipelines;
    BaconPipeline *current_pipeline;
    GPtrArray *current_argv;
    GPtrArray *current_redirs;
    guint i;
	gboolean need_command = FALSE;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);
    g_return_val_if_fail(error == NULL || *error == NULL, NULL);

    tokens = bacon_parser_tokenize(self, text);
    if (tokens == NULL || tokens->len == 0) {
		g_set_error_literal(error, G_SHELL_ERROR, G_SHELL_ERROR_BAD_QUOTING,
							"Unterminated quote or invalid redirection");
        if (tokens != NULL)
            g_ptr_array_unref(tokens);
        return NULL;
    }

    pipelines = g_ptr_array_new_with_free_func(g_object_unref);
    current_pipeline = bacon_pipeline_new();
    current_argv = g_ptr_array_new_with_free_func(g_free);
    current_redirs = g_ptr_array_new_with_free_func(
        (GDestroyNotify)bacon_redirection_free);

    for (i = 0; i < tokens->len; i++) {
        BaconToken *tok;

        tok = g_ptr_array_index(tokens, i);

        if (tok->type == BACON_TOKEN_WORD) {
			need_command = FALSE;
            /* "!" at the start of a pipeline negates its exit code */
            if (current_argv->len == 0 &&
                bacon_pipeline_get_stages(current_pipeline)->len == 0 &&
                g_strcmp0(tok->text, "!") == 0)
            {
                bacon_pipeline_set_negate(current_pipeline, TRUE);
                continue;
            }

            /*
             * Filename expansion (globbing). Only words that contain
             * unquoted glob metacharacters are eligible; quoted patterns
             * carry globbable == FALSE and are kept literally. On no
             * match, bacon_glob_expand() returns the original pattern,
             * which matches bash's default (non-nullglob) behavior.
             */
            if (tok->globbable) {
                GPtrArray *matches;

                matches = bacon_glob_expand(tok->text);
                if (matches != NULL) {
                    g_ptr_array_extend_and_steal(current_argv, matches);
                } else {
                    g_ptr_array_add(current_argv, g_strdup(tok->text));
                }
            } else {
                g_ptr_array_add(current_argv, g_strdup(tok->text));
            }
            continue;
        }

        /* Redirection: consume the next WORD token as the target */
        if (is_redirect_token(tok->type)) {
            BaconRedirectionMode mode;
            gint fd;
            BaconRedirection *redir;
            gboolean clobber;
            BaconParserPrivate *pp;

            mode = redirect_mode_from_token(tok);
            fd = redirect_fd_from_token(tok);
			if (fd < 0)
				goto syntax_error;

            /* noclobber: set clobber=FALSE for output redirections
             * when the shell has BACON_FLAG_NOCLOBBER set */
            clobber = TRUE;
            pp = bacon_parser_get_instance_private(self);
            if (pp->shell != NULL && mode == BACON_REDIR_OUTPUT) {
                BaconFlags sflags;

                sflags = bacon_shell_get_flags(pp->shell);
                if (sflags & BACON_FLAG_NOCLOBBER)
                    clobber = FALSE;
            }
			if (g_str_has_suffix(tok->text, ">|"))
				clobber = TRUE;

			if (i + 1 >= tokens->len ||
				((BaconToken *)g_ptr_array_index(tokens, i + 1))->type != BACON_TOKEN_WORD)
				goto syntax_error;

            if ((i + 1) < tokens->len) {
                BaconToken *next_tok;

                next_tok = g_ptr_array_index(tokens, i + 1);
                if (next_tok->type == BACON_TOKEN_WORD) {
					g_autofree gchar *literal_target = NULL;
					const gchar *target = next_tok->text;

					/* A quoted filename such as '&1' is a file, not
					 * descriptor duplication. Only >& / <& imply dup. */
					if (target[0] == '&' && !g_str_has_suffix(tok->text, "&") &&
						mode != BACON_REDIR_HEREDOC && mode != BACON_REDIR_HERESTRING) {
						literal_target = g_strconcat("./", target, NULL);
						target = literal_target;
					}
                    redir = bacon_redirection_new(mode, fd,
												  target, clobber);
                    g_ptr_array_add(current_redirs, redir);

                    /* &> and &>> also redirect stderr to stdout */
                    if (tok->type == BACON_TOKEN_REDIRECT_BOTH ||
                        tok->type == BACON_TOKEN_REDIRECT_BOTH_APPEND)
                    {
                        BaconRedirection *err_redir;

                        err_redir = bacon_redirection_new(
                            BACON_REDIR_ERR_OUTPUT, 2, "&1", TRUE);
                        g_ptr_array_add(current_redirs, err_redir);
                    }
                    i++;  /* consume the target token */
                }
            }
            continue;
        }

        /* Pipe: finish current stage, start a new one */
        if (tok->type == BACON_TOKEN_PIPE ||
            tok->type == BACON_TOKEN_PIPE_STDERR) {
			if (current_argv->len == 0 || i + 1 >= tokens->len ||
				((BaconToken *)g_ptr_array_index(tokens, i + 1))->type == BACON_TOKEN_EOF)
				goto syntax_error;
			if (current_argv->len == 0 && current_redirs->len > 0)
				g_ptr_array_add(current_argv, g_strdup(":"));
            if (current_argv->len > 0) {
                BaconPipelineStage *stage;
                guint j;

                stage = bacon_pipeline_stage_new(current_argv);
                for (j = 0; j < current_redirs->len; j++) {
                    BaconRedirection *r;

                    r = g_ptr_array_index(current_redirs, j);
                    bacon_pipeline_stage_add_redirection(stage, r);
                }
                /* |& means redirect stderr to stdout before piping */
                if (tok->type == BACON_TOKEN_PIPE_STDERR) {
                    BaconRedirection *r;

                    r = bacon_redirection_new(BACON_REDIR_ERR_OUTPUT,
                                              2, "&1", TRUE);
                    bacon_pipeline_stage_add_redirection(stage, r);
                }
                bacon_pipeline_add_stage(current_pipeline, stage);
                g_object_unref(stage);
            }
            g_ptr_array_set_size(current_argv, 0);
            g_ptr_array_set_size(current_redirs, 0);
			need_command = TRUE;
            continue;
        }

        /* Chain operators: &&, ||, ; — finish current pipeline */
        if (tok->type == BACON_TOKEN_AND ||
            tok->type == BACON_TOKEN_OR ||
            tok->type == BACON_TOKEN_SEMICOLON ||
            tok->type == BACON_TOKEN_NEWLINE ||
            tok->type == BACON_TOKEN_EOF) {
			if (need_command && tok->type == BACON_TOKEN_NEWLINE)
				continue;
			if (need_command)
				goto syntax_error;
			if ((tok->type == BACON_TOKEN_AND || tok->type == BACON_TOKEN_OR) &&
				current_argv->len == 0)
				goto syntax_error;

            /* Finish current stage */
			if (current_argv->len == 0 && current_redirs->len > 0)
				g_ptr_array_add(current_argv, g_strdup(":"));
            if (current_argv->len > 0) {
                BaconPipelineStage *stage;
                guint j;

                stage = bacon_pipeline_stage_new(current_argv);
                for (j = 0; j < current_redirs->len; j++) {
                    BaconRedirection *r;

                    r = g_ptr_array_index(current_redirs, j);
                    bacon_pipeline_stage_add_redirection(stage, r);
                }
                bacon_pipeline_add_stage(current_pipeline, stage);
                g_object_unref(stage);
            }
            g_ptr_array_set_size(current_argv, 0);
            g_ptr_array_set_size(current_redirs, 0);

            /* Set operator and add pipeline if it has stages */
            if (bacon_pipeline_get_stages(current_pipeline)->len > 0) {
                BaconPipelineOperator op;

                op = BACON_PIPELINE_OP_NONE;
                if (tok->type == BACON_TOKEN_AND)
                    op = BACON_PIPELINE_OP_AND;
                else if (tok->type == BACON_TOKEN_OR)
                    op = BACON_PIPELINE_OP_OR;
                else if (tok->type == BACON_TOKEN_SEMICOLON)
                    op = BACON_PIPELINE_OP_SEQ;

                bacon_pipeline_set_operator(current_pipeline, op);
                g_ptr_array_add(pipelines, current_pipeline);
                current_pipeline = bacon_pipeline_new();
            }

			if (tok->type == BACON_TOKEN_AND || tok->type == BACON_TOKEN_OR)
				need_command = TRUE;

            continue;
        }

        /* Background operator */
        if (tok->type == BACON_TOKEN_AMPERSAND) {
            /* Finish current stage */
			if (current_argv->len == 0 && current_redirs->len > 0)
				g_ptr_array_add(current_argv, g_strdup(":"));
            if (current_argv->len > 0) {
                BaconPipelineStage *stage;
                guint j;

                stage = bacon_pipeline_stage_new(current_argv);
                for (j = 0; j < current_redirs->len; j++) {
                    BaconRedirection *r;

                    r = g_ptr_array_index(current_redirs, j);
                    bacon_pipeline_stage_add_redirection(stage, r);
                }
                bacon_pipeline_add_stage(current_pipeline, stage);
                g_object_unref(stage);
            }
            g_ptr_array_set_size(current_argv, 0);
            g_ptr_array_set_size(current_redirs, 0);

            bacon_pipeline_set_background(current_pipeline, TRUE);

            if (bacon_pipeline_get_stages(current_pipeline)->len > 0) {
                g_ptr_array_add(pipelines, current_pipeline);
                current_pipeline = bacon_pipeline_new();
            }
            continue;
        }
    }

    /* Handle any remaining tokens */
	if (current_argv->len == 0 && current_redirs->len > 0)
		g_ptr_array_add(current_argv, g_strdup(":"));
    if (current_argv->len > 0) {
        BaconPipelineStage *stage;
        guint j;

        stage = bacon_pipeline_stage_new(current_argv);
        for (j = 0; j < current_redirs->len; j++) {
            BaconRedirection *r;

            r = g_ptr_array_index(current_redirs, j);
            bacon_pipeline_stage_add_redirection(stage, r);
        }
        bacon_pipeline_add_stage(current_pipeline, stage);
        g_object_unref(stage);
    }

    if (bacon_pipeline_get_stages(current_pipeline)->len > 0) {
        g_ptr_array_add(pipelines, current_pipeline);
    } else {
        g_object_unref(current_pipeline);
    }

    g_ptr_array_unref(current_argv);
    g_ptr_array_unref(current_redirs);
    g_ptr_array_unref(tokens);

    if (pipelines->len == 0) {
        g_ptr_array_unref(pipelines);
        return NULL;
    }

    return pipelines;

syntax_error:
	g_set_error_literal(error, G_SHELL_ERROR, G_SHELL_ERROR_FAILED,
						"Expected a command or redirection target");
	g_object_unref(current_pipeline);
	g_ptr_array_unref(current_argv);
	g_ptr_array_unref(current_redirs);
	g_ptr_array_unref(tokens);
	g_ptr_array_unref(pipelines);
	return NULL;
}

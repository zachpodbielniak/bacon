/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-parser.c - Shell command parser implementation */

#define BACON_COMPILATION
#include "bacon-parser.h"
#include "bacon-scan-private.h"
#include "bacon-shell.h"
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
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdio.h>
#include <fnmatch.h>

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

/*
 * Recursive descent parser for shell arithmetic expressions.
 * Supports: integers, variable references, +, -, *, /, %, **,
 * comparisons (==, !=, <, >, <=, >=), logical (&&, ||, !),
 * bitwise (&, |, ^, ~, <<, >>), ternary (? :), unary +/-,
 * parentheses, and assignment (=, +=, -=, *=, /=, %=,
 * <<=, >>=, &=, ^=, |=).
 */

typedef struct
{
	const gchar      *pos;
	BaconEnvironment *env;
	gboolean read_only;  /* nothing may be assigned */
	gboolean error;      /* something was to be */
} ArithCtx;

static long long arith_parse_ternary(ArithCtx *ctx);

static void
arith_skip_ws(ArithCtx *ctx)
{
	while (*ctx->pos == ' ' || *ctx->pos == '\t')
		ctx->pos++;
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
		val = arith_parse_ternary(ctx);
		arith_skip_ws(ctx);
		if (*ctx->pos == ')')
			ctx->pos++;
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
			gchar buf[32];

			ctx->pos++;
			val = arith_parse_ternary(ctx);
			g_snprintf(buf, sizeof(buf), "%lld", val);
			bacon_environment_set(ctx->env, name, buf);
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
			gchar buf[32];

			op = ctx->pos[0];
			ctx->pos += 2;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			switch (op) {
			case '+': cur += val; break;
			case '-': cur -= val; break;
			case '*': cur *= val; break;
			case '/': cur = (val != 0) ? cur / val : 0; break;
			case '%': cur = (val != 0) ? cur % val : 0; break;
			case '&': cur &= val; break;
			case '^': cur ^= val; break;
			case '|': cur |= val; break;
			}
			g_snprintf(buf, sizeof(buf), "%lld", cur);
			bacon_environment_set(ctx->env, name, buf);
			g_free(name);
			return cur;
		}
		if (ctx->pos[0] == '<' && ctx->pos[1] == '<' &&
		    ctx->pos[2] == '=')
		{
			long long cur;
			gchar buf[32];

			ctx->pos += 3;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			cur <<= val;
			g_snprintf(buf, sizeof(buf), "%lld", cur);
			bacon_environment_set(ctx->env, name, buf);
			g_free(name);
			return cur;
		}
		if (ctx->pos[0] == '>' && ctx->pos[1] == '>' &&
		    ctx->pos[2] == '=')
		{
			long long cur;
			gchar buf[32];

			ctx->pos += 3;
			cur = arith_lookup_var(ctx, name);
			val = arith_parse_ternary(ctx);
			cur >>= val;
			g_snprintf(buf, sizeof(buf), "%lld", cur);
			bacon_environment_set(ctx->env, name, buf);
			g_free(name);
			return cur;
		}

		val = arith_lookup_var(ctx, name);
		g_free(name);
		return val;
	}

	/* Unknown character — return 0 */
	return 0;
}

static long long
arith_parse_unary(ArithCtx *ctx)
{
	arith_skip_ws(ctx);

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
			long long right;

			ctx->pos++;
			right = arith_parse_power(ctx);
			/* the smallest number has no positive counterpart, and
			 * the processor traps on it */
			left = right == 0 ? 0 : right == -1 ?
			       (long long)-(unsigned long long)left : left / right;
		} else if (*ctx->pos == '%' && ctx->pos[1] != '=') {
			long long right;

			ctx->pos++;
			right = arith_parse_power(ctx);
			left = (right != 0 && right != -1) ? left % right : 0;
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
			ctx->pos += 2;
			left = left && arith_parse_bitor(ctx);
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
			ctx->pos += 2;
			left = left || arith_parse_logand(ctx);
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
		if_true = arith_parse_ternary(ctx);
		arith_skip_ws(ctx);
		if (*ctx->pos == ':')
			ctx->pos++;
		if_false = arith_parse_ternary(ctx);
		return cond ? if_true : if_false;
	}
	return cond;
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
arith_evaluate(const gchar      *expr,
               BaconEnvironment *env)
{
	ArithCtx ctx = { NULL, NULL, FALSE, FALSE };
	long long result;

	ctx.pos = expr;
	ctx.env = env;

	result = arith_parse_ternary(&ctx);

	return g_strdup_printf("%lld", result);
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
	ArithCtx ctx = { NULL, NULL, FALSE, FALSE };

	(void)self;
	ctx.pos = expr;
	ctx.env = env;

	return arith_parse_ternary(&ctx);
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
	ArithCtx ctx = { NULL, NULL, TRUE, FALSE };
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
	if (ctx.error || *ctx.pos != '\0' || value < 0 || value > SUBSCRIPT_MAX_INDEX) {
		g_printerr("bacon: %s[%.*s]: bad array subscript\n", name,
		           SUBSCRIPT_MAX_LENGTH, subscript);
		return FALSE;
	}
	*index = (guint)value;
	return TRUE;
}

/* ---- Variable expansion ---- */

static gchar *expand_variables_internal(BaconParser *self, const gchar *text,
                                        BaconEnvironment *env, gboolean protect);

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
	g_autofree gchar *quoted = NULL;
	g_autofree gchar *expanded = NULL;
	gchar *subscript = NULL;
	const gchar *end = bacon_scan_index(bracket);

	/* as the target of an assignment, where nothing is split */
	source = g_strdup_printf("a%.*s=", (gint)(end - bracket), bracket);
	quoted = bacon_scan_quote_subscripts(source);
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

	if (bracket == NULL)
		return bacon_environment_get(env, parameter);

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

        if (pipe(pipefd) < 0)
            return g_strdup("");

        pid = fork();
        if (pid < 0) {
            close(pipefd[0]);
            close(pipefd[1]);
            return g_strdup("");
        }

        if (pid == 0) {
            /* Child: flush any inherited stdout buffer to the original
             * fd (so it is not re-emitted into the capture pipe), then
             * redirect stdout to the pipe and run @cmd in-shell. */
            gint child_exit;

            fflush(stdout);
            close(pipefd[0]);
            dup2(pipefd[1], STDOUT_FILENO);
            close(pipefd[1]);

            signal(SIGPIPE, SIG_DFL);

            child_exit = bacon_shell_execute_line(pp->shell, cmd);
            fflush(stdout);
            _exit(child_exit);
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
	       (start - 1 == text || g_ascii_isspace(start[-2])) &&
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
                                g_string_append_printf(result, "%u",
                                                       arr->len);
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
                                                   value
                                                   ? strlen(value) : 0);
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
                                           value ? strlen(value) : 0);
                    g_free(var_name);
                    p = close_brace + 1;
                    continue;
                }

                /* ${!arr[@]} — array indices / associative keys */
                if (*start == '!') {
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

                                for (ai = 0; ai < arr->len; ai++) {
                                    if (ai > 0)
										append_field_break(result, ' ', *subscript == '@' && !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
                                    g_string_append_printf(result, "%u",
                                                           ai);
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

                    /*
                     * ${!var} — scalar indirect: look up @var, treat its
                     * value as the name of another variable, and expand
                     * that variable (one level, matching bash).  Unset
                     * @var or an unset target yields the empty string.
                     */
                    {
                        g_autofree gchar *iname = NULL;
                        const gchar *ref_val;

                        iname = g_strndup(start + 1,
                                          (gsize)(close_brace - start - 1));
                        ref_val = get_parameter(self, env, iname);
                        if (ref_val != NULL && ref_val[0] != '\0') {
                            const gchar *target;

                            target = bacon_environment_get(env, ref_val);
                            if (target != NULL)
								append_expansion(result, target, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        }
                        p = close_brace + 1;
                        continue;
                    }
                }

                /* ${arr[N]}, ${arr[@]}, ${arr[*]}, ${map[key]} */
                {
                    const gchar *bracket;

                    bracket = parameter_subscript(start);
                    if (bracket != NULL && bracket < close_brace &&
                        bacon_scan_index(bracket) == close_brace)
                    {
                        gchar *aname;
                        gchar *subscript;
                        GPtrArray *arr;
                        GHashTable *assoc;

                        aname = g_strndup(start,
                                          (gsize)(bracket - start));
                        subscript = g_strndup(
                            bracket + 1,
                            (gsize)(close_brace - 1 - bracket - 1));

                        arr = bacon_environment_get_array(env, aname);
                        assoc = bacon_environment_get_assoc(env, aname);

                        /* As written: "@" in quotes, or as the value of a
                         * variable, is a key. */
                        if (g_strcmp0(subscript, "@") == 0 ||
                            g_strcmp0(subscript, "*") == 0)
                        {
                            /* All elements */
                            if (arr != NULL) {
                                guint ai;

                                for (ai = 0; ai < arr->len; ai++) {
                                    const gchar *elem;

                                    elem = g_ptr_array_index(arr, ai);
                                    if (ai > 0)
										append_field_break(result, ' ', *subscript == '@' && !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
                                    if (elem != NULL)
										append_expansion(result, elem, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                }
                            } else if (assoc != NULL) {
                                GHashTableIter hi;
                                gpointer hv;
                                gboolean first;

                                first = TRUE;
                                g_hash_table_iter_init(&hi, assoc);
                                while (g_hash_table_iter_next(&hi,
                                                              NULL, &hv))
                                {
                                    if (!first)
										append_field_break(result, ' ', *subscript == '@' && !in_assignment, in_double_quote, protect, field_ifs(env, in_assignment));
									append_expansion(result, (const gchar *)hv, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                    first = FALSE;
                                }
                            }
                        } else {
                            g_autofree gchar *element = NULL;

                            element = g_strndup(start, (gsize)(close_brace - start));
                            value = get_parameter(self, env, element);
                            if (value != NULL)
								append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        }

						/* As for "$@": no elements, no word. */
						if (g_strcmp0(subscript, "@") == 0 && protect && in_double_quote &&
							(arr == NULL || arr->len == 0) &&
							(assoc == NULL || g_hash_table_size(assoc) == 0) &&
							is_lone_quoted_word(text, start - 2, close_brace + 1)) {
							g_string_truncate(result, result->len - 1);
							in_double_quote = FALSE;
							close_brace++;
						}

                        g_free(aname);
                        g_free(subscript);
                        p = close_brace + 1;
                        continue;
                    }
                }

                /* Find the operator position inside ${...} */
                {
                    const gchar *scan;
                    const gchar *op_pos = NULL;
                    gchar op_char = '\0';
                    gchar op_char2 = '\0';

                    /* `%` and `#` in a subscript are not operators here */
                    scan = parameter_subscript(start);
                    scan = scan != NULL ? bacon_scan_index(scan) : start;
                    for (; scan < close_brace; scan++) {
                        if (*scan == ':') {
                            if ((scan + 1) < close_brace) {
                                gchar nc;

                                nc = *(scan + 1);
                                if (nc == '-' || nc == '+' ||
                                    nc == '=' || nc == '?')
                                {
                                    op_pos = scan;
                                    op_char = ':';
                                    op_char2 = nc;
                                    break;
                                }
                                /* ${var:offset} or ${var:offset:length} */
                                if (g_ascii_isdigit(nc) || nc == '-') {
                                    op_pos = scan;
                                    op_char = 'S'; /* substring */
                                    break;
                                }
                            }
                        }
                        if (*scan == '%' || *scan == '#') {
                            op_pos = scan;
                            op_char = *scan;
                            if ((scan + 1) < close_brace &&
                                *(scan + 1) == *scan)
                            {
                                op_char2 = *scan;
                            }
                            break;
                        }
                        if (*scan == '/' && scan > start) {
                            op_pos = scan;
                            op_char = '/';
                            if ((scan + 1) < close_brace &&
                                *(scan + 1) == '/')
                            {
                                op_char2 = '/';
                            }
                            break;
                        }
                        if (*scan == '^' && scan > start) {
                            op_pos = scan;
                            op_char = '^';
                            if ((scan + 1) < close_brace &&
                                *(scan + 1) == '^')
                            {
                                op_char2 = '^';
                            }
                            break;
                        }
                        if (*scan == ',' && scan > start) {
                            op_pos = scan;
                            op_char = ',';
                            if ((scan + 1) < close_brace &&
                                *(scan + 1) == ',')
                            {
                                op_char2 = ',';
                            }
                            break;
                        }
                    }

                    if (op_pos == NULL) {
                        /* Simple ${VAR} */
                        var_name = g_strndup(start,
                                             (gsize)(close_brace - start));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL)
							append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        g_free(var_name);
                    } else if (op_char == ':' && op_char2 == '-') {
                        /* ${VAR:-default} */
                        gchar *def_value;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        def_value = g_strndup(op_pos + 2,
                                              (gsize)(close_brace - op_pos - 2));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL && value[0] != '\0')
							append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
						else {
							g_autofree gchar *fallback = expand_variables_internal(self, def_value, env, FALSE);
							append_expansion(result, fallback, -1, in_double_quote, protect, field_ifs(env, in_assignment));
						}
                        g_free(var_name);
                        g_free(def_value);
                    } else if (op_char == ':' && op_char2 == '+') {
                        /* ${VAR:+value} — use value if VAR is set */
                        gchar *alt_value;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        alt_value = g_strndup(op_pos + 2,
                                              (gsize)(close_brace - op_pos - 2));
                        value = get_parameter(self, env, var_name);
						if (value != NULL && value[0] != '\0') {
							g_autofree gchar *alternate = expand_variables_internal(self, alt_value, env, FALSE);
							append_expansion(result, alternate, -1, in_double_quote, protect, field_ifs(env, in_assignment));
						}
                        g_free(var_name);
                        g_free(alt_value);
                    } else if (op_char == ':' && op_char2 == '=') {
                        /* ${VAR:=default} — assign default if unset */
                        gchar *def_value;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        def_value = g_strndup(op_pos + 2,
                                              (gsize)(close_brace - op_pos - 2));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL && value[0] != '\0') {
							append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        } else {
							g_autofree gchar *fallback = expand_variables_internal(self, def_value, env, FALSE);
							set_parameter(self, env, var_name, fallback);
							append_expansion(result, fallback, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        }
                        g_free(var_name);
                        g_free(def_value);
                    } else if (op_char == ':' && op_char2 == '?') {
                        /* ${VAR:?message} — error if unset */
                        gchar *msg;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        msg = g_strndup(op_pos + 2,
                                        (gsize)(close_brace - op_pos - 2));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL && value[0] != '\0') {
							append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        } else {
                            g_printerr("%s: %s\n", var_name,
                                       msg[0] ? msg : "parameter null or not set");
                        }
                        g_free(var_name);
                        g_free(msg);
                    } else if (op_char == 'S') {
                        /* ${var:offset} or ${var:offset:length} */
                        gchar *rest;
                        glong offset;
                        glong len;
                        gsize val_len;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        rest = g_strndup(op_pos + 1,
                                         (gsize)(close_brace - op_pos - 1));
                        value = get_parameter(self, env, var_name);

                        if (value != NULL) {
                            gchar *colon2;

                            val_len = strlen(value);
                            colon2 = strchr(rest, ':');
                            if (colon2 != NULL) {
                                *colon2 = '\0';
                                offset = strtol(rest, NULL, 10);
                                len = strtol(colon2 + 1, NULL, 10);
                            } else {
                                offset = strtol(rest, NULL, 10);
                                len = (glong)val_len;
                            }
                            if (offset < 0)
                                offset = (glong)val_len + offset;
                            if (offset < 0) offset = 0;
                            if (offset < (glong)val_len) {
                                glong avail;

                                avail = (glong)val_len - offset;
                                if (len > avail) len = avail;
                                if (len > 0)
									append_expansion(result, value + offset, len, in_double_quote, protect, field_ifs(env, in_assignment));
                            }
                        }
                        g_free(var_name);
                        g_free(rest);
                    } else if (op_char == '#') {
                        /* ${var#pattern} or ${var##pattern} */
                        gchar *pattern;
                        gboolean greedy;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        greedy = (op_char2 == '#');
                        pattern = g_strndup(
                            op_pos + (greedy ? 2 : 1),
                            (gsize)(close_brace - op_pos - (greedy ? 2 : 1)));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL) {
                            gsize vlen;
                            gsize i;
                            gboolean matched;

                            vlen = strlen(value);
                            matched = FALSE;
                            if (greedy) {
                                for (i = vlen; i > 0; i--) {
                                    gchar *sub;

                                    sub = g_strndup(value, i);
                                    if (g_pattern_match_simple(pattern, sub)) {
										append_expansion(result, value + i, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                        matched = TRUE;
                                        g_free(sub);
                                        break;
                                    }
                                    g_free(sub);
                                }
                            } else {
                                for (i = 1; i <= vlen; i++) {
                                    gchar *sub;

                                    sub = g_strndup(value, i);
                                    if (g_pattern_match_simple(pattern, sub)) {
										append_expansion(result, value + i, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                        matched = TRUE;
                                        g_free(sub);
                                        break;
                                    }
                                    g_free(sub);
                                }
                            }
                            if (!matched)
								append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        }
                        g_free(var_name);
                        g_free(pattern);
                    } else if (op_char == '%') {
                        /* ${var%pattern} or ${var%%pattern} */
                        gchar *pattern;
                        gboolean greedy;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        greedy = (op_char2 == '%');
                        pattern = g_strndup(
                            op_pos + (greedy ? 2 : 1),
                            (gsize)(close_brace - op_pos - (greedy ? 2 : 1)));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL) {
                            gsize vlen;
                            gsize i;
                            gboolean matched;

                            vlen = strlen(value);
                            matched = FALSE;
                            if (greedy) {
                                for (i = 0; i < vlen; i++) {
                                    if (g_pattern_match_simple(pattern,
                                                               value + i))
                                    {
										append_expansion(result, value, (gssize)i, in_double_quote, protect, field_ifs(env, in_assignment));
                                        matched = TRUE;
                                        break;
                                    }
                                }
                            } else {
                                for (i = vlen; i > 0; i--) {
                                    if (g_pattern_match_simple(pattern,
                                                               value + i))
                                    {
										append_expansion(result, value, (gssize)i, in_double_quote, protect, field_ifs(env, in_assignment));
                                        matched = TRUE;
                                        break;
                                    }
                                }
                                /* Try offset 0 last for shortest suffix */
                                if (!matched &&
                                    g_pattern_match_simple(pattern, value))
                                {
                                    matched = TRUE;
                                }
                            }
                            if (!matched)
								append_expansion(result, value, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                        }
                        g_free(var_name);
                        g_free(pattern);
                    } else if (op_char == '/') {
                        /* ${var/pattern/replacement}
                         * ${var//pattern/replacement}
                         * ${var/#pattern/replacement}  (anchor to start)
                         * ${var/%pattern/replacement}  (anchor to end) */
                        gchar *spec;
                        gchar *slash;
                        gchar *pattern;
                        gchar *replacement;
                        gboolean global;
                        gchar anchor;

                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        global = (op_char2 == '/');
                        spec = g_strndup(
                            op_pos + (global ? 2 : 1),
                            (gsize)(close_brace - op_pos - (global ? 2 : 1)));

                        /*
                         * A leading '#' or '%' in the pattern anchors
                         * the match to the start or end of the value,
                         * matching bash ${var/#pat/rep} / ${var/%pat/rep}.
                         */
                        anchor = 0;
                        if (spec[0] == '#' || spec[0] == '%') {
                            gchar *shifted;

                            anchor = spec[0];
                            shifted = g_strdup(spec + 1);
                            g_free(spec);
                            spec = shifted;
                        }

                        slash = strchr(spec, '/');
                        if (slash != NULL) {
                            pattern = g_strndup(spec,
                                                (gsize)(slash - spec));
                            replacement = g_strdup(slash + 1);
                        } else {
                            pattern = g_strdup(spec);
                            replacement = g_strdup("");
                        }

                        value = get_parameter(self, env, var_name);
                        if (value != NULL) {
                            gchar *res;

                            res = glob_replace(value, pattern,
                                               replacement, global, anchor);
							append_expansion(result, res, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                            g_free(res);
                        }
                        g_free(var_name);
                        g_free(spec);
                        g_free(pattern);
                        g_free(replacement);
                    } else if (op_char == '^') {
                        /* ${var^} uppercase first, ${var^^} uppercase all */
                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL) {
                            if (op_char2 == '^') {
                                gchar *upper;

                                upper = g_ascii_strup(value, -1);
								append_expansion(result, upper, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                g_free(upper);
                            } else {
                                if (value[0] != '\0') {
									gchar initial[2] = { g_ascii_toupper(value[0]), '\0' };
									append_expansion(result, initial, 1, in_double_quote, protect, field_ifs(env, in_assignment));
									append_expansion(result, value + 1, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                }
                            }
                        }
                        g_free(var_name);
                    } else if (op_char == ',') {
                        /* ${var,} lowercase first, ${var,,} lowercase all */
                        var_name = g_strndup(start,
                                             (gsize)(op_pos - start));
                        value = get_parameter(self, env, var_name);
                        if (value != NULL) {
                            if (op_char2 == ',') {
                                gchar *lower;

                                lower = g_ascii_strdown(value, -1);
								append_expansion(result, lower, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                g_free(lower);
                            } else {
                                if (value[0] != '\0') {
									gchar initial[2] = { g_ascii_tolower(value[0]), '\0' };
									append_expansion(result, initial, 1, in_double_quote, protect, field_ifs(env, in_assignment));
									append_expansion(result, value + 1, -1, in_double_quote, protect, field_ifs(env, in_assignment));
                                }
                            }
                        }
                        g_free(var_name);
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

                val_str = arith_evaluate(expr, env);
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
                for (pi = 1; pi <= 99; pi++) {
                    gchar key[4];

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
                for (pi = 1; pi <= 99; pi++) {
                    gchar key[4];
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
                for (pi = 1; pi <= 99; pi++) {
                    gchar key[4];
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
            if (*p == '_') {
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
            if (g_ascii_isalpha(*p)) {
                const gchar *start;
                gchar *var_name;
                const gchar *value;

                start = p;
                while (p < end_ptr &&
                       (g_ascii_isalnum(*p) || *p == '_')) {
                    p++;
                }

                var_name = g_strndup(start, (gsize)(p - start));
                value = bacon_environment_get(env, var_name);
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
            const gchar *start;
            gchar *cmd;
            gchar *output;

            p++;
            start = p;
            while (p < end_ptr && *p != '`') {
                if (*p == '\\' && (p + 1) < end_ptr &&
                    (*(p + 1) == '`' || *(p + 1) == '$' ||
                     *(p + 1) == '\\'))
                {
                    p++;
                }
                p++;
            }
            cmd = g_strndup(start, (gsize)(p - start));
            if (p < end_ptr)
                p++;  /* skip closing ` */

            output = run_cmdsub_in_shell(self, cmd);
			append_expansion(result, output, -1, in_double_quote, protect, field_ifs(env, in_assignment));
            g_free(output);
            g_free(cmd);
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

            if (pipe(pipefd) < 0) {
                g_printerr("bacon: pipe() failed: %s\n",
                           g_strerror(errno));
                g_free(cmd);
                continue;
            }

            pid = fork();
            if (pid < 0) {
                g_printerr("bacon: fork() failed: %s\n",
                           g_strerror(errno));
                close(pipefd[0]);
                close(pipefd[1]);
                g_free(cmd);
                continue;
            }

            if (pid == 0) {
                /* Child process */
                if (is_input) {
                    /* <(cmd): child writes to pipe, parent reads */
                    close(pipefd[0]);
                    dup2(pipefd[1], STDOUT_FILENO);
                    close(pipefd[1]);
                } else {
                    /* >(cmd): child reads from pipe, parent writes */
                    close(pipefd[1]);
                    dup2(pipefd[0], STDIN_FILENO);
                    close(pipefd[0]);
                }

                /* Reset signal dispositions */
                signal(SIGPIPE, SIG_DFL);

                {
                    BaconParserPrivate *pp;

                    pp = bacon_parser_get_instance_private(self);
                    if (pp->shell != NULL) {
                        gint child_exit;

                        fflush(stdout);
                        child_exit = bacon_shell_execute_line(pp->shell,
                                                               cmd);
                        fflush(stdout);
                        _exit(child_exit);
                    }
                }

                /* No attached shell: fall back to /bin/sh -c. */
                execlp("/bin/sh", "/bin/sh", "-c", cmd, NULL);
                _exit(127);
            }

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

/**
 * expand_tilde_word:
 * @word: a single word that may start with '~'
 * @home: the user's home directory
 *
 * If @word starts with '~' followed by end-of-string or '/',
 * replace the '~' with @home.  Otherwise return a copy unchanged.
 */
static gchar *
expand_tilde_word(const gchar *word,
                  const gchar *home)
{
    if (word[0] != '~')
        return g_strdup(word);

    if (word[1] == '\0')
        return g_strdup(home);

    if (word[1] == '/')
        return g_strconcat(home, word + 1, NULL);

    /* ~user form — not implemented yet, pass through */
    return g_strdup(word);
}

gchar *
bacon_parser_expand_tilde(BaconParser  *self,
                          const gchar *text)
{
    const gchar *home;
    GString *result;
    const gchar *p;
    gboolean in_single_quote;
    gboolean in_double_quote;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    home = g_get_home_dir();
    if (home == NULL)
        return g_strdup(text);

    /* Fast path: no tilde anywhere */
    if (strchr(text, '~') == NULL)
        return g_strdup(text);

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

        /*
         * Expand ~ only when unquoted and at a word boundary:
         * start of string, or preceded by whitespace.
         */
        if (*p == '~' && !in_single_quote && !in_double_quote) {
            gboolean at_word_start;

            at_word_start = (p == text)
                || p[-1] == ' '
                || p[-1] == '\t';

            if (at_word_start) {
                const gchar *end;
                gchar *word;
                gchar *expanded;

                /* Grab the whole word up to whitespace or end */
                end = p;
                while (*end != '\0' && *end != ' ' && *end != '\t')
                    end++;

                word = g_strndup(p, (gsize)(end - p));
                expanded = expand_tilde_word(word, home);
                g_string_append(result, expanded);
                g_free(word);
                g_free(expanded);
                p = end;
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

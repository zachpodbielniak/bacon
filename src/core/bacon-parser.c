/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-parser.c - Shell command parser implementation */

#define BACON_COMPILATION
#include "bacon-parser.h"
#include "bacon-pipeline.h"
#include "bacon-pipeline-stage.h"
#include "bacon-environment.h"
#include "bacon-glob.h"
#include "../boxed/bacon-token.h"
#include "../boxed/bacon-redirection.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>
#include <unistd.h>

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
 *
 * Reads characters until a closing single quote is found.
 * Returns the pointer past the closing quote, or @end on error.
 */
static const gchar *
read_single_quoted(const gchar *p, const gchar *end, GString *out)
{
    while (p < end && *p != '\'') {
        g_string_append_c(out, *p);
        p++;
    }
    if (p < end)
        p++;  /* skip closing quote */
    return p;
}

/**
 * read_double_quoted:
 * @p: pointer into the input (positioned after the opening ")
 * @end: end of input
 * @out: GString to append characters to
 *
 * Reads characters until a closing double quote, handling backslash
 * escapes for $, `, \, ", and newline.
 */
static const gchar *
read_double_quoted(const gchar *p, const gchar *end, GString *out)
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
    if (p < end)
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

        if (*p == '>') {
            if ((p + 1) < end && *(p + 1) == '>') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_REDIRECT_APPEND,
                                                ">>", line, col, 2));
                p += 2;
                col += 2;
            } else {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_REDIRECT_OUT,
                                                ">", line, col, 1));
                p++;
                col++;
            }
            continue;
        }

        if (*p == '<') {
            if ((p + 1) < end && *(p + 1) == '<') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_HEREDOC,
                                                "<<", line, col, 2));
                p += 2;
                col += 2;
            } else {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_REDIRECT_IN,
                                                "<", line, col, 1));
                p++;
                col++;
            }
            continue;
        }

        /* 2> and 2>> stderr redirections */
        if (*p == '2' && (p + 1) < end && *(p + 1) == '>') {
            if ((p + 2) < end && *(p + 2) == '>') {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_REDIRECT_ERR,
                                                "2>>", line, col, 3));
                p += 3;
                col += 3;
            } else {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_REDIRECT_ERR,
                                                "2>", line, col, 2));
                p += 2;
                col += 2;
            }
            continue;
        }

        /* Word (possibly with quotes and escapes) */
        {
            GString *word;
            guint start_col;

            word = g_string_new(NULL);
            start_col = col;

            while (p < end && *p != ' ' && *p != '\t' && *p != '\n' &&
                   !is_operator_start(*p)) {
                if (*p == '\\' && (p + 1) < end) {
                    /* Escaped character */
                    if (*(p + 1) != '\n') {
                        g_string_append_c(word, *(p + 1));
                    }
                    p += 2;
                    col += 2;
                } else if (*p == '\'') {
                    p++;
                    col++;
                    p = read_single_quoted(p, end, word);
                    col++;  /* closing quote */
                } else if (*p == '"') {
                    p++;
                    col++;
                    p = read_double_quoted(p, end, word);
                    col++;  /* closing quote */
                } else {
                    /* Check for 2> in the middle of a word */
                    if (*p == '2' && (p + 1) < end && *(p + 1) == '>')
                        break;
                    g_string_append_c(word, *p);
                    p++;
                    col++;
                }
            }

            if (word->len > 0) {
                g_ptr_array_add(tokens,
                                 bacon_token_new(BACON_TOKEN_WORD, word->str,
                                                line, start_col,
                                                (guint)word->len));
            }

            g_string_free(word, TRUE);
        }
    }

    /* Append EOF token */
    g_ptr_array_add(tokens,
                     bacon_token_new(BACON_TOKEN_EOF, "", line, col, 0));

    return tokens;
}

/* ---- Variable expansion ---- */

gchar *
bacon_parser_expand_variables(BaconParser      *self,
                              const gchar     *text,
                              BaconEnvironment *env)
{
    GString *result;
    const gchar *p;
    const gchar *end_ptr;

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);
    g_return_val_if_fail(BACON_IS_ENVIRONMENT(env), NULL);

    result = g_string_new(NULL);
    p = text;
    end_ptr = text + strlen(text);

    while (p < end_ptr) {
        if (*p == '\\' && (p + 1) < end_ptr && *(p + 1) == '$') {
            /* Escaped dollar sign */
            g_string_append_c(result, '$');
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
                const gchar *colon;
                gchar *var_name;
                const gchar *value;

                p++;
                start = p;
                close_brace = strchr(p, '}');
                if (close_brace == NULL) {
                    /* Unterminated — pass through literally */
                    g_string_append(result, "${");
                    continue;
                }

                /* Check for ${VAR:-default} */
                colon = NULL;
                {
                    const gchar *scan;

                    for (scan = start; scan < close_brace; scan++) {
                        if (*scan == ':' && (scan + 1) < close_brace &&
                            *(scan + 1) == '-') {
                            colon = scan;
                            break;
                        }
                    }
                }

                if (colon != NULL) {
                    gchar *def_value;

                    var_name = g_strndup(start, (gsize)(colon - start));
                    def_value = g_strndup(colon + 2,
                                          (gsize)(close_brace - colon - 2));

                    value = bacon_environment_get(env, var_name);
                    if (value != NULL && value[0] != '\0') {
                        g_string_append(result, value);
                    } else {
                        g_string_append(result, def_value);
                    }

                    g_free(var_name);
                    g_free(def_value);
                } else {
                    var_name = g_strndup(start,
                                         (gsize)(close_brace - start));
                    value = bacon_environment_get(env, var_name);
                    if (value != NULL)
                        g_string_append(result, value);
                    g_free(var_name);
                }

                p = close_brace + 1;
                continue;
            }

            /* $(command) — command substitution */
            if (*p == '(') {
                const gchar *start;
                gint depth;
                gchar *cmd;
                gchar *output;
                gchar *trimmed;
                GError *err = NULL;

                p++;
                start = p;
                depth = 1;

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

                /* Execute via /bin/sh -c */
                {
                    gchar *std_out = NULL;
                    gint exit_status;
                    gchar *argv[4];

                    argv[0] = "/bin/sh";
                    argv[1] = "-c";
                    argv[2] = cmd;
                    argv[3] = NULL;

                    if (g_spawn_sync(NULL, argv, NULL,
                                     G_SPAWN_STDERR_TO_DEV_NULL,
                                     NULL, NULL,
                                     &std_out, NULL,
                                     &exit_status, &err)) {
                        output = std_out;
                    } else {
                        g_clear_error(&err);
                        output = g_strdup("");
                    }
                }

                /* Trim trailing newlines */
                if (output != NULL) {
                    gsize len;

                    len = strlen(output);
                    while (len > 0 && output[len - 1] == '\n') {
                        output[len - 1] = '\0';
                        len--;
                    }
                }

                trimmed = (output != NULL) ? output : g_strdup("");
                g_string_append(result, trimmed);
                g_free(trimmed);
                g_free(cmd);
                continue;
            }

            /* $? — last exit code */
            if (*p == '?') {
                /* TODO: hook into shell's last_exit_code */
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
                value = bacon_environment_get(env, var_name);
                if (value != NULL)
                    g_string_append(result, value);
                g_free(var_name);
                continue;
            }

            /* Unrecognised $ — pass through */
            g_string_append_c(result, '$');
            continue;
        }

        /* Regular character */
        g_string_append_c(result, *p);
        p++;
    }

    return g_string_free(result, FALSE);
}

/* ---- Tilde expansion ---- */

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

    result = g_string_new(NULL);
    p = text;
    in_single_quote = FALSE;
    in_double_quote = FALSE;

    while (*p != '\0') {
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
            type == BACON_TOKEN_HEREDOC);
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
    if (token->type == BACON_TOKEN_REDIRECT_ERR) {
        if (g_str_has_suffix(text, ">>"))
            return BACON_REDIR_ERR_APPEND;
        return BACON_REDIR_ERR_OUTPUT;
    }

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
    if (token->type == BACON_TOKEN_REDIRECT_IN ||
        token->type == BACON_TOKEN_HEREDOC)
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

    g_return_val_if_fail(BACON_IS_PARSER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);
    g_return_val_if_fail(error == NULL || *error == NULL, NULL);

    tokens = bacon_parser_tokenize(self, text);
    if (tokens == NULL || tokens->len == 0) {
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
            g_ptr_array_add(current_argv, g_strdup(tok->text));
            continue;
        }

        /* Redirection: consume the next WORD token as the target */
        if (is_redirect_token(tok->type)) {
            BaconRedirectionMode mode;
            gint fd;
            BaconRedirection *redir;

            mode = redirect_mode_from_token(tok);
            fd = redirect_fd_from_token(tok);

            if ((i + 1) < tokens->len) {
                BaconToken *next_tok;

                next_tok = g_ptr_array_index(tokens, i + 1);
                if (next_tok->type == BACON_TOKEN_WORD) {
                    redir = bacon_redirection_new(mode, fd,
                                                  next_tok->text, TRUE);
                    g_ptr_array_add(current_redirs, redir);
                    i++;  /* consume the target token */
                }
            }
            continue;
        }

        /* Pipe: finish current stage, start a new one */
        if (tok->type == BACON_TOKEN_PIPE) {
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
            continue;
        }

        /* Chain operators: &&, ||, ; — finish current pipeline */
        if (tok->type == BACON_TOKEN_AND ||
            tok->type == BACON_TOKEN_OR ||
            tok->type == BACON_TOKEN_SEMICOLON ||
            tok->type == BACON_TOKEN_NEWLINE ||
            tok->type == BACON_TOKEN_EOF) {

            /* Finish current stage */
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

            continue;
        }

        /* Background operator */
        if (tok->type == BACON_TOKEN_AMPERSAND) {
            /* Finish current stage */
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
}

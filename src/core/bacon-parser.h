/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-parser.h - Shell command parser */

#ifndef BACON_PARSER_H
#define BACON_PARSER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_PARSER (bacon_parser_get_type())

G_DECLARE_FINAL_TYPE(BaconParser, bacon_parser, BACON, PARSER, GObject)

/**
 * bacon_parser_expand_shell_words:
 * @self: a parser
 * @text: unexpanded shell words
 * @env: variable environment
 *
 * Expand variables and substitutions while escaping resulting data for
 * the subsequent tokenizer. Quotes and operators in values stay literal.
 *
 * Returns: (transfer full): expanded words with quoting preserved
 */
gchar *bacon_parser_expand_shell_words(BaconParser *self, const gchar *text,
									  BaconEnvironment *env);

/**
 * bacon_parser_new:
 * @shell: (transfer none): the owning #BaconShell (weak reference)
 *
 * Creates a new #BaconParser associated with @shell.
 *
 * Returns: (transfer full): a new #BaconParser
 */
BaconParser *bacon_parser_new (BaconShell *shell);

/**
 * bacon_parser_parse:
 * @self: a #BaconParser
 * @text: the command line text to parse
 * @error: return location for a #GError, or %NULL
 *
 * Parses @text into a list of #BaconPipeline objects.  Multiple
 * pipelines are produced when the input contains ;, &&, or ||
 * operators.
 *
 * Returns: (transfer full) (element-type BaconPipeline) (nullable):
 *     a #GPtrArray of #BaconPipeline, or %NULL on parse error.
 *     Free the array with g_ptr_array_unref().
 */
GPtrArray *bacon_parser_parse (BaconParser   *self,
                               const gchar  *text,
                               GError      **error);

/**
 * bacon_parser_tokenize:
 * @self: a #BaconParser
 * @text: the text to tokenize
 *
 * Splits @text into a flat array of #BaconToken.  This is the
 * lexer pass before the parser groups tokens into pipelines.
 *
 * Returns: (transfer full) (element-type BaconToken): a #GPtrArray
 *     of #BaconToken.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_parser_tokenize (BaconParser  *self,
                                  const gchar *text);

/**
 * bacon_parser_expand_variables:
 * @self: a #BaconParser
 * @text: the text containing $VAR references
 * @env: the #BaconEnvironment to look up values in
 *
 * Expands variable references ($VAR, ${VAR}, ${VAR:-default})
 * in @text.
 *
 * Returns: (transfer full): a newly-allocated string with variables
 *     expanded.  Free with g_free().
 */
gchar *bacon_parser_expand_variables (BaconParser      *self,
                                      const gchar     *text,
                                      BaconEnvironment *env);

/**
 * bacon_parser_eval_arithmetic:
 * @self: a #BaconParser
 * @expr: the arithmetic expression
 * @env: the #BaconEnvironment for variable lookups
 *
 * Evaluates a shell arithmetic expression.
 *
 * Returns: the integer result
 */
long long bacon_parser_eval_arithmetic (BaconParser      *self,
                                         const gchar     *expr,
                                         BaconEnvironment *env);

/**
 * bacon_parser_eval_subscript:
 * @self: a #BaconParser
 * @name: the name of the array
 * @subscript: its subscript, expanded
 * @env: the #BaconEnvironment for variable lookups
 * @index: (out): the element meant
 *
 * Evaluates the subscript of an indexed array.  Nothing is assigned by it,
 * and a negative one counts from the end.
 *
 * Returns: %TRUE if it is an index; otherwise the error has been printed
 */
gboolean bacon_parser_eval_subscript (BaconParser      *self,
                                      const gchar      *name,
                                      const gchar      *subscript,
                                      BaconEnvironment *env,
                                      guint            *index);

/**
 * bacon_parser_expand_glob:
 * @self: a #BaconParser
 * @pattern: a glob pattern
 *
 * Expands a glob pattern against the filesystem.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     matching paths.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_parser_expand_glob (BaconParser  *self,
                                     const gchar *pattern);

/**
 * bacon_parser_expand_tilde:
 * @self: a #BaconParser
 * @text: shell source
 *
 * Replaces each ~ that starts a word of @text, or a part of a value like
 * that of PATH, by the home directory.  The result is source as well: a
 * directory with a character that means something in one is quoted in it.
 *
 * Returns: (transfer full): the source.  Free with g_free().
 */
gchar *bacon_parser_expand_tilde (BaconParser  *self,
                                   const gchar *text);

/**
 * bacon_parser_expand_braces:
 * @self: a #BaconParser
 * @text: the text containing brace expressions
 *
 * Expands brace expressions ({a,b,c}, {1..10}, {a..z}) in @text.
 *
 * Returns: (transfer full): a newly-allocated string with braces
 *     expanded.  Free with g_free().
 */
gchar *bacon_parser_expand_braces (BaconParser  *self,
                                    const gchar *text);

/**
 * bacon_parser_expand_history:
 * @self: a #BaconParser
 * @text: the text containing history references
 * @history: the #BaconHistory to look up entries in
 *
 * Expands history references (!!, !$, !^, !*, !N, !-N, !string)
 * in @text.
 *
 * Returns: (transfer full): a newly-allocated string with history
 *     expanded.  Free with g_free().
 */
gchar *bacon_parser_expand_history (BaconParser  *self,
                                     const gchar *text,
                                     BaconHistory *history);

G_END_DECLS

#endif /* BACON_PARSER_H */

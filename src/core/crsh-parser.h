/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-parser.h - Shell command parser */

#ifndef CRSH_PARSER_H
#define CRSH_PARSER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_PARSER (crsh_parser_get_type())

G_DECLARE_FINAL_TYPE(CrshParser, crsh_parser, CRSH, PARSER, GObject)

/**
 * crsh_parser_new:
 * @shell: (transfer none): the owning #CrshShell (weak reference)
 *
 * Creates a new #CrshParser associated with @shell.
 *
 * Returns: (transfer full): a new #CrshParser
 */
CrshParser *crsh_parser_new (CrshShell *shell);

/**
 * crsh_parser_parse:
 * @self: a #CrshParser
 * @text: the command line text to parse
 * @error: return location for a #GError, or %NULL
 *
 * Parses @text into a list of #CrshPipeline objects.  Multiple
 * pipelines are produced when the input contains ;, &&, or ||
 * operators.
 *
 * Returns: (transfer full) (element-type CrshPipeline) (nullable):
 *     a #GPtrArray of #CrshPipeline, or %NULL on parse error.
 *     Free the array with g_ptr_array_unref().
 */
GPtrArray *crsh_parser_parse (CrshParser   *self,
                               const gchar  *text,
                               GError      **error);

/**
 * crsh_parser_tokenize:
 * @self: a #CrshParser
 * @text: the text to tokenize
 *
 * Splits @text into a flat array of #CrshToken.  This is the
 * lexer pass before the parser groups tokens into pipelines.
 *
 * Returns: (transfer full) (element-type CrshToken): a #GPtrArray
 *     of #CrshToken.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_parser_tokenize (CrshParser  *self,
                                  const gchar *text);

/**
 * crsh_parser_expand_variables:
 * @self: a #CrshParser
 * @text: the text containing $VAR references
 * @env: the #CrshEnvironment to look up values in
 *
 * Expands variable references ($VAR, ${VAR}, ${VAR:-default})
 * in @text.
 *
 * Returns: (transfer full): a newly-allocated string with variables
 *     expanded.  Free with g_free().
 */
gchar *crsh_parser_expand_variables (CrshParser      *self,
                                      const gchar     *text,
                                      CrshEnvironment *env);

/**
 * crsh_parser_expand_glob:
 * @self: a #CrshParser
 * @pattern: a glob pattern
 *
 * Expands a glob pattern against the filesystem.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     matching paths.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_parser_expand_glob (CrshParser  *self,
                                     const gchar *pattern);

/**
 * crsh_parser_expand_tilde:
 * @self: a #CrshParser
 * @text: a string possibly starting with ~
 *
 * Expands a leading ~ to the user's home directory.
 *
 * Returns: (transfer full): the expanded string.  Free with g_free().
 */
gchar *crsh_parser_expand_tilde (CrshParser  *self,
                                   const gchar *text);

G_END_DECLS

#endif /* CRSH_PARSER_H */

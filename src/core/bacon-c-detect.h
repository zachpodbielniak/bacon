/*
 * bacon-c-detect.h - C/shell discrimination heuristics
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_C_DETECT_H
#define BACON_C_DETECT_H

#include <glib.h>

G_BEGIN_DECLS

/* The complete list of known C type keywords */
extern const gchar *bacon_c_type_keywords[];

gboolean  bacon_c_detect_is_type_start    (const gchar *text);
gboolean  bacon_c_detect_is_declaration   (const gchar *text, gchar **c_code, gchar **rest);
gboolean  bacon_c_detect_is_expression    (const gchar *text, gchar **c_expr, gchar **rest);
gboolean  bacon_c_detect_is_block_start   (const gchar *text);
gboolean  bacon_c_detect_looks_like_c     (const gchar *text);
gboolean  bacon_c_detect_is_file_scope    (const gchar *line);
void      bacon_c_detect_count_braces     (const gchar *line, int *depth);
void      bacon_c_detect_partition_code   (const gchar *code, GString *file_scope, GString *main_body);

G_END_DECLS

#endif /* BACON_C_DETECT_H */

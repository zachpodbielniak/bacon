/*
 * bacon-lsp-region-analyzer.c - C/shell region analysis for bacon documents
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-region-analyzer.h"
#include "core/bacon-c-detect.h"

#include <string.h>

/* Helper: check if accumulated C string ends with continuation char */
static gboolean
is_continuation(GString *accum)
{
    gsize i;

    if (accum == NULL || accum->len < 2)
        return FALSE;

    i = accum->len - 1;
    while (i > 0 && (accum->str[i] == '\n' ||
                     accum->str[i] == ' ' ||
                     accum->str[i] == '\t'))
        i--;

    return (accum->str[i] == ',' ||
            accum->str[i] == '(' ||
            accum->str[i] == '\\');
}

/* Helper: check if a # line is a C preprocessor directive */
static gboolean
is_preprocessor(const gchar *line)
{
    const gchar *after;

    after = line + 1;
    while (*after == ' ' || *after == '\t')
        after++;

    return (strncmp(after, "include", 7) == 0 ||
            strncmp(after, "define", 6) == 0 ||
            strncmp(after, "ifdef", 5) == 0 ||
            strncmp(after, "ifndef", 6) == 0 ||
            strncmp(after, "if", 2) == 0 ||
            strncmp(after, "else", 4) == 0 ||
            strncmp(after, "elif", 4) == 0 ||
            strncmp(after, "endif", 5) == 0 ||
            strncmp(after, "pragma", 6) == 0 ||
            strncmp(after, "undef", 5) == 0);
}

/* Flush accumulated C region into the result list */
static GSList *
flush_c_region(GSList *regions, GString *accum, guint start_line,
               guint end_line, guint group_index)
{
    BaconLspRegion *r;

    if (accum == NULL || accum->len == 0)
        return regions;

    r = bacon_lsp_region_new(BACON_LSP_LANG_C,
                             start_line, 0,
                             end_line, G_MAXUINT,
                             accum->str,
                             group_index);
    return g_slist_append(regions, r);
}

/* Flush accumulated shell region into the result list */
static GSList *
flush_shell_region(GSList *regions, GString *accum, guint start_line,
                   guint end_line)
{
    BaconLspRegion *r;

    if (accum == NULL || accum->len == 0)
        return regions;

    r = bacon_lsp_region_new(BACON_LSP_LANG_SHELL,
                             start_line, 0,
                             end_line, G_MAXUINT,
                             accum->str,
                             0);
    return g_slist_append(regions, r);
}

GSList *
bacon_lsp_analyze_regions(const gchar *text)
{
    gchar **lines;
    guint i;
    guint nlines;
    GSList *regions;
    GString *c_accum;
    GString *sh_accum;
    int brace_depth;
    guint c_group;
    guint c_start;
    guint sh_start;

    if (text == NULL || text[0] == '\0')
        return NULL;

    lines = g_strsplit(text, "\n", -1);
    nlines = g_strv_length(lines);
    regions = NULL;
    c_accum = NULL;
    sh_accum = NULL;
    brace_depth = 0;
    c_group = 0;
    c_start = 0;
    sh_start = 0;

    for (i = 0; i < nlines; i++) {
        const gchar *line;
        const gchar *stripped;

        line = lines[i];
        stripped = line;
        while (*stripped == ' ' || *stripped == '\t')
            stripped++;

        /* Inside braces — always C */
        if (brace_depth > 0) {
            /* Flush any pending shell */
            if (sh_accum != NULL) {
                regions = flush_shell_region(regions, sh_accum, sh_start, i > 0 ? i - 1 : 0);
                g_string_free(sh_accum, TRUE);
                sh_accum = NULL;
            }
            if (c_accum == NULL) {
                c_accum = g_string_new(NULL);
                c_start = i;
            }
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            bacon_c_detect_count_braces(stripped, &brace_depth);
            continue;
        }

        /* C line continuation */
        if (c_accum != NULL && is_continuation(c_accum)) {
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            bacon_c_detect_count_braces(stripped, &brace_depth);
            continue;
        }

        /* Blank lines — don't break C accumulation */
        if (stripped[0] == '\0') {
            if (c_accum != NULL) {
                g_string_append_c(c_accum, '\n');
            } else if (sh_accum != NULL) {
                g_string_append_c(sh_accum, '\n');
            }
            continue;
        }

        /* Comment vs preprocessor */
        if (stripped[0] == '#') {
            if (is_preprocessor(stripped)) {
                /* Flush shell, accumulate as C */
                if (sh_accum != NULL) {
                    regions = flush_shell_region(regions, sh_accum, sh_start, i > 0 ? i - 1 : 0);
                    g_string_free(sh_accum, TRUE);
                    sh_accum = NULL;
                }
                if (c_accum == NULL) {
                    c_accum = g_string_new(NULL);
                    c_start = i;
                }
                g_string_append(c_accum, line);
                g_string_append_c(c_accum, '\n');
            } else {
                /* Shell comment — flush C, accumulate as shell */
                if (c_accum != NULL) {
                    regions = flush_c_region(regions, c_accum, c_start, i > 0 ? i - 1 : 0, c_group);
                    g_string_free(c_accum, TRUE);
                    c_accum = NULL;
                    c_group++;
                    brace_depth = 0;
                }
                if (sh_accum == NULL) {
                    sh_accum = g_string_new(NULL);
                    sh_start = i;
                }
                g_string_append(sh_accum, line);
                g_string_append_c(sh_accum, '\n');
            }
            continue;
        }

        /* C expression with pipe (e.g., g_print(...) | grep) */
        {
            gchar *c_expr = NULL;
            gchar *rest = NULL;

            if (bacon_c_detect_is_expression(stripped, &c_expr, &rest)) {
                if (rest != NULL && rest[0] != '\0') {
                    /* Flush C accum first */
                    if (c_accum != NULL) {
                        regions = flush_c_region(regions, c_accum, c_start, i > 0 ? i - 1 : 0, c_group);
                        g_string_free(c_accum, TRUE);
                        c_accum = NULL;
                        c_group++;
                        brace_depth = 0;
                    }
                    /* Flush shell */
                    if (sh_accum != NULL) {
                        regions = flush_shell_region(regions, sh_accum, sh_start, i > 0 ? i - 1 : 0);
                        g_string_free(sh_accum, TRUE);
                        sh_accum = NULL;
                    }
                    /* This line is a mixed C+shell — treat as shell for LSP
                     * (both completions should work) */
                    if (sh_accum == NULL) {
                        sh_accum = g_string_new(NULL);
                        sh_start = i;
                    }
                    g_string_append(sh_accum, line);
                    g_string_append_c(sh_accum, '\n');
                    g_free(c_expr);
                    g_free(rest);
                    continue;
                }
                g_free(c_expr);
                g_free(rest);
            }
        }

        /* C line — accumulate */
        if (bacon_c_detect_looks_like_c(stripped)) {
            /* Flush shell */
            if (sh_accum != NULL) {
                regions = flush_shell_region(regions, sh_accum, sh_start, i > 0 ? i - 1 : 0);
                g_string_free(sh_accum, TRUE);
                sh_accum = NULL;
            }
            if (c_accum == NULL) {
                c_accum = g_string_new(NULL);
                c_start = i;
            }
            g_string_append(c_accum, line);
            g_string_append_c(c_accum, '\n');
            bacon_c_detect_count_braces(stripped, &brace_depth);
            continue;
        }

        /* Shell line */
        if (c_accum != NULL) {
            regions = flush_c_region(regions, c_accum, c_start, i > 0 ? i - 1 : 0, c_group);
            g_string_free(c_accum, TRUE);
            c_accum = NULL;
            c_group++;
            brace_depth = 0;
        }
        if (sh_accum == NULL) {
            sh_accum = g_string_new(NULL);
            sh_start = i;
        }
        g_string_append(sh_accum, line);
        g_string_append_c(sh_accum, '\n');
    }

    /* Flush remaining */
    if (c_accum != NULL) {
        regions = flush_c_region(regions, c_accum, c_start, nlines > 0 ? nlines - 1 : 0, c_group);
        g_string_free(c_accum, TRUE);
    }
    if (sh_accum != NULL) {
        regions = flush_shell_region(regions, sh_accum, sh_start, nlines > 0 ? nlines - 1 : 0);
        g_string_free(sh_accum, TRUE);
    }

    g_strfreev(lines);
    return regions;
}

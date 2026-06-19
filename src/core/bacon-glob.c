/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-glob.c - Glob pattern expansion implementation */

#define BACON_COMPILATION
#include "bacon-glob.h"

#include <fnmatch.h>
#include <gio/gio.h>
#include <string.h>

/**
 * SECTION:bacon-glob
 * @title: BaconGlob
 * @short_description: Glob pattern expansion
 *
 * #BaconGlob provides filename expansion ("globbing") using standard
 * shell wildcard patterns.  It uses g_file_enumerate_children() for
 * directory listing and fnmatch() for pattern matching.
 */

struct _BaconGlob
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconGlob, bacon_glob, G_TYPE_OBJECT)

static void
bacon_glob_class_init(BaconGlobClass *klass)
{
    (void)klass;
}

static void
bacon_glob_init(BaconGlob *self)
{
    (void)self;
}

BaconGlob *
bacon_glob_new(void)
{
    return g_object_new(BACON_TYPE_GLOB, NULL);
}

/**
 * has_glob_chars:
 * @s: a string to check
 *
 * Returns %TRUE if @s contains any glob metacharacters.
 */
static gboolean
has_glob_chars(const gchar *s)
{
    const gchar *p;

    for (p = s; *p != '\0'; p++) {
        if (*p == '*' || *p == '?' || *p == '[')
            return TRUE;
    }
    return FALSE;
}

/**
 * glob_expand_dir:
 * @dir_path: the directory to search
 * @pattern: the filename pattern (may contain wildcards)
 * @results: (element-type utf8): array to append matching paths to
 *
 * Enumerates the entries of @dir_path and appends those matching
 * @pattern to @results.
 */
static void
glob_expand_dir(const gchar *dir_path,
                const gchar *pattern,
                GPtrArray   *results)
{
    GFile *dir;
    GFileEnumerator *enumerator;
    GFileInfo *info;
    GError *error = NULL;
    const gchar *name;

    dir = g_file_new_for_path(dir_path);
    enumerator = g_file_enumerate_children(dir,
                                            G_FILE_ATTRIBUTE_STANDARD_NAME ","
                                            G_FILE_ATTRIBUTE_STANDARD_TYPE,
                                            G_FILE_QUERY_INFO_NONE,
                                            NULL,
                                            &error);
    if (enumerator == NULL) {
        g_clear_error(&error);
        g_object_unref(dir);
        return;
    }

    while ((info = g_file_enumerator_next_file(enumerator, NULL, NULL)) != NULL) {
        name = g_file_info_get_name(info);

        /* Skip hidden files unless the pattern explicitly starts with '.' */
        if (name[0] == '.' && pattern[0] != '.') {
            g_object_unref(info);
            continue;
        }

        if (fnmatch(pattern, name, 0) == 0) {
            gchar *full;

            if (g_strcmp0(dir_path, ".") == 0) {
                full = g_strdup(name);
            } else {
                full = g_build_filename(dir_path, name, NULL);
            }
            g_ptr_array_add(results, full);
        }

        g_object_unref(info);
    }

    g_object_unref(enumerator);
    g_object_unref(dir);
}

/**
 * glob_expand_recursive:
 * @dir_path: base directory
 * @segments: (array zero-terminated=1): remaining path segments
 * @seg_index: current index into @segments
 * @n_segments: total number of segments
 * @results: (element-type utf8): array to append matching paths to
 *
 * Recursively expands a multi-segment glob pattern.  Each segment
 * of the path is expanded independently, with directories matched
 * at intermediate levels.
 */
static void
glob_expand_recursive(const gchar  *dir_path,
                      gchar       **segments,
                      guint         seg_index,
                      guint         n_segments,
                      GPtrArray    *results)
{
    const gchar *seg;
    GPtrArray *matches;
    guint i;

    if (seg_index >= n_segments)
        return;

    seg = segments[seg_index];

    /* Last segment: match files/dirs in this directory */
    if (seg_index == n_segments - 1) {
        glob_expand_dir(dir_path, seg, results);
        return;
    }

    /* Intermediate segment: match directories, then recurse */
    if (!has_glob_chars(seg)) {
        /* No glob chars — just descend literally */
        gchar *next_dir;

        if (g_strcmp0(dir_path, ".") == 0) {
            next_dir = g_strdup(seg);
        } else {
            next_dir = g_build_filename(dir_path, seg, NULL);
        }

        if (g_file_test(next_dir, G_FILE_TEST_IS_DIR)) {
            glob_expand_recursive(next_dir, segments, seg_index + 1,
                                  n_segments, results);
        }

        g_free(next_dir);
        return;
    }

    /* Intermediate segment with glob chars: enumerate and filter dirs */
    matches = g_ptr_array_new_with_free_func(g_free);
    glob_expand_dir(dir_path, seg, matches);

    for (i = 0; i < matches->len; i++) {
        const gchar *match_path;

        match_path = g_ptr_array_index(matches, i);
        if (g_file_test(match_path, G_FILE_TEST_IS_DIR)) {
            glob_expand_recursive(match_path, segments, seg_index + 1,
                                  n_segments, results);
        }
    }

    g_ptr_array_unref(matches);
}

static gint
compare_strings(gconstpointer a, gconstpointer b)
{
    const gchar * const *sa = a;
    const gchar * const *sb = b;
    return g_strcmp0(*sa, *sb);
}

GPtrArray *
bacon_glob_expand(const gchar *pattern)
{
    GPtrArray *results;
    gchar **segments;
    guint n_segments;
    const gchar *dir_path;

    g_return_val_if_fail(pattern != NULL, NULL);

    results = g_ptr_array_new_with_free_func(g_free);

    /* If no glob chars, return the pattern as-is */
    if (!has_glob_chars(pattern)) {
        g_ptr_array_add(results, g_strdup(pattern));
        return results;
    }

    /* Split into path segments */
    segments = g_strsplit(pattern, "/", -1);
    n_segments = g_strv_length(segments);

    if (n_segments == 0) {
        g_strfreev(segments);
        g_ptr_array_add(results, g_strdup(pattern));
        return results;
    }

    /* Determine the starting directory */
    if (pattern[0] == '/') {
        dir_path = "/";
        /* Skip the empty first segment from leading / */
        if (n_segments > 1 && segments[0][0] == '\0') {
            guint i;
            gchar **shifted;

            shifted = g_new0(gchar *, n_segments);
            for (i = 1; i < n_segments; i++) {
                shifted[i - 1] = segments[i];
                segments[i] = NULL;
            }
            shifted[n_segments - 1] = NULL;
            g_free(segments[0]);
            g_free(segments);
            segments = shifted;
            n_segments--;
        }
    } else {
        dir_path = ".";
    }

    glob_expand_recursive(dir_path, segments, 0, n_segments, results);

    g_strfreev(segments);

    /* If nothing matched, return the original pattern */
    if (results->len == 0) {
        g_ptr_array_add(results, g_strdup(pattern));
        return results;
    }

    /*
     * Preserve an explicit "./" prefix.  The recursive expander descends
     * a leading "." segment as the current directory and yields bare
     * names (e.g. "script.sh" for "./scr*.sh"), but bash keeps the
     * literal "./" in the result so that the path still refers to the
     * current directory rather than being looked up via PATH.  Re-prefix
     * each relative match with "./" when the pattern began with "./".
     */
    if (g_str_has_prefix(pattern, "./")) {
        guint r;

        for (r = 0; r < results->len; r++) {
            gchar *match;
            gchar *prefixed;

            match = g_ptr_array_index(results, r);
            if (match[0] == '/' || g_str_has_prefix(match, "./"))
                continue;

            prefixed = g_strconcat("./", match, NULL);
            g_ptr_array_index(results, r) = prefixed;
            g_free(match);
        }
    }

    /* Sort results alphabetically */
    g_ptr_array_sort(results, compare_strings);

    return results;
}

gboolean
bacon_glob_matches(const gchar *pattern,
                   const gchar *text)
{
    g_return_val_if_fail(pattern != NULL, FALSE);
    g_return_val_if_fail(text != NULL, FALSE);

    return fnmatch(pattern, text, 0) == 0;
}

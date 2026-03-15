/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-glob.h - Glob pattern expansion */

#ifndef BACON_GLOB_H
#define BACON_GLOB_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_GLOB (bacon_glob_get_type())

G_DECLARE_FINAL_TYPE(BaconGlob, bacon_glob, BACON, GLOB, GObject)

/**
 * bacon_glob_new:
 *
 * Creates a new #BaconGlob instance.
 *
 * Returns: (transfer full): a new #BaconGlob
 */
BaconGlob *bacon_glob_new (void);

/**
 * bacon_glob_expand:
 * @pattern: a glob pattern (e.g. "*.c", "src/[star][star]/[star].h")
 *
 * Expands @pattern against the filesystem and returns all matching
 * paths, sorted alphabetically.  If no files match, the pattern is
 * returned unchanged as a single-element array.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     newly-allocated path strings.  Free the array (and its
 *     elements) with g_ptr_array_unref().
 */
GPtrArray *bacon_glob_expand (const gchar *pattern);

/**
 * bacon_glob_matches:
 * @pattern: a glob pattern
 * @text: the string to test
 *
 * Tests whether @text matches @pattern using standard glob rules
 * (*, ?, [...]).
 *
 * Returns: %TRUE if @text matches @pattern
 */
gboolean bacon_glob_matches (const gchar *pattern,
                             const gchar *text);

G_END_DECLS

#endif /* BACON_GLOB_H */

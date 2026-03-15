/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-glob.h - Glob pattern expansion */

#ifndef CRSH_GLOB_H
#define CRSH_GLOB_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_GLOB (crsh_glob_get_type())

G_DECLARE_FINAL_TYPE(CrshGlob, crsh_glob, CRSH, GLOB, GObject)

/**
 * crsh_glob_new:
 *
 * Creates a new #CrshGlob instance.
 *
 * Returns: (transfer full): a new #CrshGlob
 */
CrshGlob *crsh_glob_new (void);

/**
 * crsh_glob_expand:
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
GPtrArray *crsh_glob_expand (const gchar *pattern);

/**
 * crsh_glob_matches:
 * @pattern: a glob pattern
 * @text: the string to test
 *
 * Tests whether @text matches @pattern using standard glob rules
 * (*, ?, [...]).
 *
 * Returns: %TRUE if @text matches @pattern
 */
gboolean crsh_glob_matches (const gchar *pattern,
                             const gchar *text);

G_END_DECLS

#endif /* CRSH_GLOB_H */

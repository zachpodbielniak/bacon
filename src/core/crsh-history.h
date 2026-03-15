/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-history.h - File-backed command history */

#ifndef CRSH_HISTORY_H
#define CRSH_HISTORY_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_HISTORY (crsh_history_get_type())

G_DECLARE_FINAL_TYPE(CrshHistory, crsh_history, CRSH, HISTORY, GObject)

/**
 * crsh_history_new:
 * @path: filesystem path to the history file
 * @max_size: maximum number of entries to keep
 *
 * Creates a new #CrshHistory.  The history file is not loaded
 * automatically; call crsh_history_load() after construction.
 *
 * Returns: (transfer full): a new #CrshHistory
 */
CrshHistory *crsh_history_new (const gchar *path,
                                guint        max_size);

/**
 * crsh_history_add:
 * @self: a #CrshHistory
 * @text: the command text to add
 *
 * Appends @text to the history.  Consecutive duplicate entries are
 * suppressed.  If the history exceeds the maximum size, the oldest
 * entries are discarded.  The #CrshHistory::entry-added signal is
 * emitted.
 */
void crsh_history_add (CrshHistory *self,
                        const gchar *text);

/**
 * crsh_history_get:
 * @self: a #CrshHistory
 * @index: zero-based index (0 is the oldest entry)
 *
 * Retrieves the history entry at @index.
 *
 * Returns: (transfer none) (nullable): the entry text, or %NULL
 *     if @index is out of range
 */
const gchar *crsh_history_get (CrshHistory *self,
                                guint        index);

/**
 * crsh_history_get_length:
 * @self: a #CrshHistory
 *
 * Returns the number of entries in the history.
 *
 * Returns: the entry count
 */
guint crsh_history_get_length (CrshHistory *self);

/**
 * crsh_history_search_prefix:
 * @self: a #CrshHistory
 * @prefix: the prefix to search for
 *
 * Returns all entries that start with @prefix, most recent first.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     newly-allocated strings.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_history_search_prefix (CrshHistory *self,
                                        const gchar *prefix);

/**
 * crsh_history_search_substring:
 * @self: a #CrshHistory
 * @text: the substring to search for
 *
 * Returns all entries that contain @text, most recent first.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     newly-allocated strings.  Free with g_ptr_array_unref().
 */
GPtrArray *crsh_history_search_substring (CrshHistory *self,
                                           const gchar *text);

/**
 * crsh_history_load:
 * @self: a #CrshHistory
 * @error: return location for a #GError, or %NULL
 *
 * Loads entries from the history file.  Any existing in-memory
 * entries are replaced.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean crsh_history_load (CrshHistory  *self,
                              GError      **error);

/**
 * crsh_history_save:
 * @self: a #CrshHistory
 * @error: return location for a #GError, or %NULL
 *
 * Writes all in-memory entries to the history file.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean crsh_history_save (CrshHistory  *self,
                              GError      **error);

/**
 * crsh_history_clear:
 * @self: a #CrshHistory
 *
 * Removes all entries from the in-memory history.  The file is
 * not modified until crsh_history_save() is called.
 */
void crsh_history_clear (CrshHistory *self);

G_END_DECLS

#endif /* CRSH_HISTORY_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-history.h - File-backed command history */

#ifndef BACON_HISTORY_H
#define BACON_HISTORY_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_HISTORY (bacon_history_get_type())

G_DECLARE_FINAL_TYPE(BaconHistory, bacon_history, BACON, HISTORY, GObject)

/**
 * bacon_history_new:
 * @path: filesystem path to the history file
 * @max_size: maximum number of entries to keep
 *
 * Creates a new #BaconHistory.  The history file is not loaded
 * automatically; call bacon_history_load() after construction.
 *
 * Returns: (transfer full): a new #BaconHistory
 */
BaconHistory *bacon_history_new (const gchar *path,
                                guint        max_size);

/**
 * bacon_history_add:
 * @self: a #BaconHistory
 * @text: the command text to add
 *
 * Appends @text to the history.  Consecutive duplicate entries are
 * suppressed.  If the history exceeds the maximum size, the oldest
 * entries are discarded.  The #BaconHistory::entry-added signal is
 * emitted.
 */
void bacon_history_add (BaconHistory *self,
                        const gchar *text);

/**
 * bacon_history_get:
 * @self: a #BaconHistory
 * @index: zero-based index (0 is the oldest entry)
 *
 * Retrieves the history entry at @index.
 *
 * Returns: (transfer none) (nullable): the entry text, or %NULL
 *     if @index is out of range
 */
const gchar *bacon_history_get (BaconHistory *self,
                                guint        index);

/**
 * bacon_history_get_length:
 * @self: a #BaconHistory
 *
 * Returns the number of entries in the history.
 *
 * Returns: the entry count
 */
guint bacon_history_get_length (BaconHistory *self);

/**
 * bacon_history_search_prefix:
 * @self: a #BaconHistory
 * @prefix: the prefix to search for
 *
 * Returns all entries that start with @prefix, most recent first.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     newly-allocated strings.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_history_search_prefix (BaconHistory *self,
                                        const gchar *prefix);

/**
 * bacon_history_search_substring:
 * @self: a #BaconHistory
 * @text: the substring to search for
 *
 * Returns all entries that contain @text, most recent first.
 *
 * Returns: (transfer full) (element-type utf8): a #GPtrArray of
 *     newly-allocated strings.  Free with g_ptr_array_unref().
 */
GPtrArray *bacon_history_search_substring (BaconHistory *self,
                                           const gchar *text);

/**
 * bacon_history_load:
 * @self: a #BaconHistory
 * @error: return location for a #GError, or %NULL
 *
 * Loads entries from the history file.  Any existing in-memory
 * entries are replaced.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean bacon_history_load (BaconHistory  *self,
                              GError      **error);

/**
 * bacon_history_save:
 * @self: a #BaconHistory
 * @error: return location for a #GError, or %NULL
 *
 * Writes all in-memory entries to the history file.
 *
 * Returns: %TRUE on success, %FALSE on error
 */
gboolean bacon_history_save (BaconHistory  *self,
                              GError      **error);

/**
 * bacon_history_clear:
 * @self: a #BaconHistory
 *
 * Removes all entries from the in-memory history.  The file is
 * not modified until bacon_history_save() is called.
 */
void bacon_history_clear (BaconHistory *self);

G_END_DECLS

#endif /* BACON_HISTORY_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-history.c - File-backed command history implementation */

#define BACON_COMPILATION
#include "bacon-history.h"
#include "../bacon-types.h"

#include <string.h>

/**
 * SECTION:bacon-history
 * @title: BaconHistory
 * @short_description: File-backed command history
 *
 * #BaconHistory stores a bounded list of previously executed command
 * lines.  Entries are persisted to a plain-text file (one command
 * per line) and can be searched by prefix or substring.
 */

typedef struct _BaconHistoryPrivate BaconHistoryPrivate;

struct _BaconHistoryPrivate
{
    GPtrArray *entries;   /* (element-type gchar*) */
    gchar     *path;
    guint      max_size;
};

struct _BaconHistory
{
    GObject parent_instance;
};

enum
{
    SIGNAL_ENTRY_ADDED,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconHistory, bacon_history, G_TYPE_OBJECT)

static void
bacon_history_finalize(GObject *object)
{
    BaconHistoryPrivate *priv;

    priv = bacon_history_get_instance_private(BACON_HISTORY(object));

    g_ptr_array_unref(priv->entries);
    g_free(priv->path);

    G_OBJECT_CLASS(bacon_history_parent_class)->finalize(object);
}

static void
bacon_history_class_init(BaconHistoryClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = bacon_history_finalize;

    /**
     * BaconHistory::entry-added:
     * @self: the history
     * @text: the command text that was added
     *
     * Emitted when a new entry is appended to the history.
     */
    signals[SIGNAL_ENTRY_ADDED] =
        g_signal_new("entry-added",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      G_TYPE_STRING);
}

static void
bacon_history_init(BaconHistory *self)
{
    BaconHistoryPrivate *priv;

    priv = bacon_history_get_instance_private(self);

    priv->entries = g_ptr_array_new_with_free_func(g_free);
    priv->path = NULL;
    priv->max_size = 10000;
}

BaconHistory *
bacon_history_new(const gchar *path,
                  guint        max_size)
{
    BaconHistory *self;
    BaconHistoryPrivate *priv;

    g_return_val_if_fail(path != NULL, NULL);
    g_return_val_if_fail(max_size > 0, NULL);

    self = g_object_new(BACON_TYPE_HISTORY, NULL);
    priv = bacon_history_get_instance_private(self);

    priv->path = g_strdup(path);
    priv->max_size = max_size;

    return self;
}

void
bacon_history_add(BaconHistory *self,
                  const gchar *text)
{
    BaconHistoryPrivate *priv;
    const gchar *last;

    g_return_if_fail(BACON_IS_HISTORY(self));
    g_return_if_fail(text != NULL);

    /* Skip empty lines */
    if (text[0] == '\0')
        return;

    priv = bacon_history_get_instance_private(self);

    /* Deduplicate consecutive entries */
    if (priv->entries->len > 0) {
        last = g_ptr_array_index(priv->entries, priv->entries->len - 1);
        if (g_strcmp0(last, text) == 0)
            return;
    }

    g_ptr_array_add(priv->entries, g_strdup(text));

    /* Trim if over max_size */
    while (priv->entries->len > priv->max_size) {
        g_ptr_array_remove_index(priv->entries, 0);
    }

    g_signal_emit(self, signals[SIGNAL_ENTRY_ADDED], 0, text);
}

const gchar *
bacon_history_get(BaconHistory *self,
                  guint        index)
{
    BaconHistoryPrivate *priv;

    g_return_val_if_fail(BACON_IS_HISTORY(self), NULL);

    priv = bacon_history_get_instance_private(self);

    if (index >= priv->entries->len)
        return NULL;

    return g_ptr_array_index(priv->entries, index);
}

guint
bacon_history_get_length(BaconHistory *self)
{
    BaconHistoryPrivate *priv;

    g_return_val_if_fail(BACON_IS_HISTORY(self), 0);

    priv = bacon_history_get_instance_private(self);

    return priv->entries->len;
}

GPtrArray *
bacon_history_search_prefix(BaconHistory *self,
                            const gchar *prefix)
{
    BaconHistoryPrivate *priv;
    GPtrArray *results;
    gint i;
    gsize prefix_len;

    g_return_val_if_fail(BACON_IS_HISTORY(self), NULL);
    g_return_val_if_fail(prefix != NULL, NULL);

    priv = bacon_history_get_instance_private(self);
    results = g_ptr_array_new_with_free_func(g_free);
    prefix_len = strlen(prefix);

    /* Iterate from newest to oldest */
    for (i = (gint)priv->entries->len - 1; i >= 0; i--) {
        const gchar *entry;

        entry = g_ptr_array_index(priv->entries, (guint)i);
        if (strncmp(entry, prefix, prefix_len) == 0) {
            g_ptr_array_add(results, g_strdup(entry));
        }
    }

    return results;
}

GPtrArray *
bacon_history_search_substring(BaconHistory *self,
                               const gchar *text)
{
    BaconHistoryPrivate *priv;
    GPtrArray *results;
    gint i;

    g_return_val_if_fail(BACON_IS_HISTORY(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    priv = bacon_history_get_instance_private(self);
    results = g_ptr_array_new_with_free_func(g_free);

    /* Iterate from newest to oldest */
    for (i = (gint)priv->entries->len - 1; i >= 0; i--) {
        const gchar *entry;

        entry = g_ptr_array_index(priv->entries, (guint)i);
        if (strstr(entry, text) != NULL) {
            g_ptr_array_add(results, g_strdup(entry));
        }
    }

    return results;
}

gboolean
bacon_history_load(BaconHistory  *self,
                   GError      **error)
{
    BaconHistoryPrivate *priv;
    gchar *contents;
    gchar **lines;
    gchar **p;

    g_return_val_if_fail(BACON_IS_HISTORY(self), FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    priv = bacon_history_get_instance_private(self);

    if (!g_file_test(priv->path, G_FILE_TEST_EXISTS))
        return TRUE;

    if (!g_file_get_contents(priv->path, &contents, NULL, error))
        return FALSE;

    /* Clear existing entries */
    g_ptr_array_set_size(priv->entries, 0);

    lines = g_strsplit(contents, "\n", -1);
    g_free(contents);

    for (p = lines; *p != NULL; p++) {
        if ((*p)[0] != '\0') {
            g_ptr_array_add(priv->entries, g_strdup(*p));
        }
    }

    g_strfreev(lines);

    /* Trim to max_size (keep the most recent) */
    while (priv->entries->len > priv->max_size) {
        g_ptr_array_remove_index(priv->entries, 0);
    }

    return TRUE;
}

gboolean
bacon_history_save(BaconHistory  *self,
                   GError      **error)
{
    BaconHistoryPrivate *priv;
    GString *buf;
    guint i;
    gchar *dir;
    gboolean ok;

    g_return_val_if_fail(BACON_IS_HISTORY(self), FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    priv = bacon_history_get_instance_private(self);

    /* Ensure the parent directory exists */
    dir = g_path_get_dirname(priv->path);
    if (g_mkdir_with_parents(dir, 0700) != 0) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_IO,
                     "Failed to create directory: %s", dir);
        g_free(dir);
        return FALSE;
    }
    g_free(dir);

    buf = g_string_new(NULL);
    for (i = 0; i < priv->entries->len; i++) {
        g_string_append(buf, (const gchar *)g_ptr_array_index(priv->entries, i));
        g_string_append_c(buf, '\n');
    }

    ok = g_file_set_contents(priv->path, buf->str, (gssize)buf->len, error);
    g_string_free(buf, TRUE);

    return ok;
}

void
bacon_history_clear(BaconHistory *self)
{
    BaconHistoryPrivate *priv;

    g_return_if_fail(BACON_IS_HISTORY(self));

    priv = bacon_history_get_instance_private(self);

    g_ptr_array_set_size(priv->entries, 0);
}

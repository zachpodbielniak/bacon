/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-history.c - Tests for the history subsystem */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <glib/gstdio.h>

/*
 * BaconHistory is not yet implemented as a standalone file, so we
 * test the history model concept using a lightweight implementation
 * that exercises add, prefix search, substring search, save/load,
 * and max size truncation.
 */

/* --- Minimal history implementation for testing --- */

typedef struct {
    GPtrArray *entries;
    guint      max_size;
} TestHistory;

static TestHistory *
test_history_new(guint max_size)
{
    TestHistory *hist;

    hist = g_new0(TestHistory, 1);
    hist->entries = g_ptr_array_new_with_free_func(g_free);
    hist->max_size = max_size;
    return hist;
}

static void
test_history_free(TestHistory *hist)
{
    g_ptr_array_unref(hist->entries);
    g_free(hist);
}

static void
test_history_add(TestHistory *hist, const gchar *entry)
{
    g_ptr_array_add(hist->entries, g_strdup(entry));

    /* Enforce max_size by removing oldest entries */
    while (hist->entries->len > hist->max_size) {
        g_ptr_array_remove_index(hist->entries, 0);
    }
}

static guint
test_history_get_length(TestHistory *hist)
{
    return hist->entries->len;
}

static const gchar *
test_history_get_entry(TestHistory *hist, guint index)
{
    if (index >= hist->entries->len)
        return NULL;
    return g_ptr_array_index(hist->entries, index);
}

static GPtrArray *
test_history_search_prefix(TestHistory *hist, const gchar *prefix)
{
    GPtrArray *results;
    guint i;

    results = g_ptr_array_new_with_free_func(g_free);

    for (i = 0; i < hist->entries->len; i++) {
        const gchar *entry;

        entry = g_ptr_array_index(hist->entries, i);
        if (g_str_has_prefix(entry, prefix)) {
            g_ptr_array_add(results, g_strdup(entry));
        }
    }

    return results;
}

static GPtrArray *
test_history_search_substring(TestHistory *hist, const gchar *substring)
{
    GPtrArray *results;
    guint i;

    results = g_ptr_array_new_with_free_func(g_free);

    for (i = 0; i < hist->entries->len; i++) {
        const gchar *entry;

        entry = g_ptr_array_index(hist->entries, i);
        if (strstr(entry, substring) != NULL) {
            g_ptr_array_add(results, g_strdup(entry));
        }
    }

    return results;
}

static gboolean
test_history_save(TestHistory *hist, const gchar *path, GError **error)
{
    GString *buf;
    guint i;

    buf = g_string_new(NULL);
    for (i = 0; i < hist->entries->len; i++) {
        g_string_append(buf, (const gchar *)g_ptr_array_index(hist->entries, i));
        g_string_append_c(buf, '\n');
    }

    {
        gboolean ok;

        ok = g_file_set_contents(path, buf->str, (gssize)buf->len, error);
        g_string_free(buf, TRUE);
        return ok;
    }
}

static gboolean
test_history_load(TestHistory *hist, const gchar *path, GError **error)
{
    gchar *contents;
    gchar **lines;
    gchar **p;

    if (!g_file_get_contents(path, &contents, NULL, error))
        return FALSE;

    lines = g_strsplit(contents, "\n", -1);
    for (p = lines; *p != NULL; p++) {
        if ((*p)[0] != '\0') {
            g_ptr_array_add(hist->entries, g_strdup(*p));
        }
    }

    g_strfreev(lines);
    g_free(contents);
    return TRUE;
}

/* --- Test cases --- */

static void
test_hist_add(void)
{
    TestHistory *hist;

    hist = test_history_new(1000);

    test_history_add(hist, "ls -la");
    test_history_add(hist, "cd /tmp");
    test_history_add(hist, "echo hello");

    g_assert_cmpuint(test_history_get_length(hist), ==, 3);
    g_assert_cmpstr(test_history_get_entry(hist, 0), ==, "ls -la");
    g_assert_cmpstr(test_history_get_entry(hist, 1), ==, "cd /tmp");
    g_assert_cmpstr(test_history_get_entry(hist, 2), ==, "echo hello");

    test_history_free(hist);
}

static void
test_hist_search_prefix(void)
{
    TestHistory *hist;
    GPtrArray *results;

    hist = test_history_new(1000);

    test_history_add(hist, "ls -la");
    test_history_add(hist, "ls /tmp");
    test_history_add(hist, "cd /home");
    test_history_add(hist, "less file.txt");

    results = test_history_search_prefix(hist, "ls");
    g_assert_cmpuint(results->len, ==, 2);
    g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "ls -la");
    g_assert_cmpstr(g_ptr_array_index(results, 1), ==, "ls /tmp");
    g_ptr_array_unref(results);

    results = test_history_search_prefix(hist, "cd");
    g_assert_cmpuint(results->len, ==, 1);
    g_ptr_array_unref(results);

    results = test_history_search_prefix(hist, "xyz");
    g_assert_cmpuint(results->len, ==, 0);
    g_ptr_array_unref(results);

    test_history_free(hist);
}

static void
test_hist_search_substring(void)
{
    TestHistory *hist;
    GPtrArray *results;

    hist = test_history_new(1000);

    test_history_add(hist, "git commit -m 'fix bug'");
    test_history_add(hist, "git push origin main");
    test_history_add(hist, "make clean");
    test_history_add(hist, "git log --oneline");

    results = test_history_search_substring(hist, "git");
    g_assert_cmpuint(results->len, ==, 3);
    g_ptr_array_unref(results);

    results = test_history_search_substring(hist, "origin");
    g_assert_cmpuint(results->len, ==, 1);
    g_assert_cmpstr(g_ptr_array_index(results, 0), ==, "git push origin main");
    g_ptr_array_unref(results);

    test_history_free(hist);
}

static void
test_hist_save_load(void)
{
    TestHistory *hist1;
    TestHistory *hist2;
    gchar *tmp_path;
    GError *error = NULL;
    gint fd;

    /* Create a temp file for testing */
    fd = g_file_open_tmp("bacon-hist-XXXXXX", &tmp_path, &error);
    g_assert_no_error(error);
    close(fd);

    hist1 = test_history_new(1000);
    test_history_add(hist1, "ls -la");
    test_history_add(hist1, "cd /tmp");
    test_history_add(hist1, "echo hello world");

    /* Save */
    g_assert_true(test_history_save(hist1, tmp_path, &error));
    g_assert_no_error(error);

    /* Load into a new history */
    hist2 = test_history_new(1000);
    g_assert_true(test_history_load(hist2, tmp_path, &error));
    g_assert_no_error(error);

    /* Verify contents match */
    g_assert_cmpuint(test_history_get_length(hist2), ==, 3);
    g_assert_cmpstr(test_history_get_entry(hist2, 0), ==, "ls -la");
    g_assert_cmpstr(test_history_get_entry(hist2, 1), ==, "cd /tmp");
    g_assert_cmpstr(test_history_get_entry(hist2, 2), ==, "echo hello world");

    /* Clean up */
    g_unlink(tmp_path);
    g_free(tmp_path);
    test_history_free(hist1);
    test_history_free(hist2);
}

static void
test_hist_max_size(void)
{
    TestHistory *hist;
    gint i;

    hist = test_history_new(5);

    /* Add 10 entries */
    for (i = 0; i < 10; i++) {
        gchar *entry;

        entry = g_strdup_printf("command %d", i);
        test_history_add(hist, entry);
        g_free(entry);
    }

    /* Should only keep the last 5 */
    g_assert_cmpuint(test_history_get_length(hist), ==, 5);
    g_assert_cmpstr(test_history_get_entry(hist, 0), ==, "command 5");
    g_assert_cmpstr(test_history_get_entry(hist, 1), ==, "command 6");
    g_assert_cmpstr(test_history_get_entry(hist, 2), ==, "command 7");
    g_assert_cmpstr(test_history_get_entry(hist, 3), ==, "command 8");
    g_assert_cmpstr(test_history_get_entry(hist, 4), ==, "command 9");

    test_history_free(hist);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/history/add",              test_hist_add);
    g_test_add_func("/history/search-prefix",    test_hist_search_prefix);
    g_test_add_func("/history/search-substring", test_hist_search_substring);
    g_test_add_func("/history/save-load",        test_hist_save_load);
    g_test_add_func("/history/max-size",         test_hist_max_size);

    return g_test_run();
}

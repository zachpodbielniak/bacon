/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-environment.c - Tests for the environment subsystem */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <stdlib.h>
#include <string.h>

/*
 * BaconEnvironment is not yet implemented as a standalone file,
 * so we test the environment model concept using a lightweight
 * GObject-based wrapper that mimics the expected interface.
 *
 * This exercises: set, get, unset, signal emission, export
 * tracking, and strv generation.
 */

/* --- Minimal BaconEnvironment implementation for testing --- */

#define TEST_TYPE_ENVIRONMENT (test_environment_get_type())

G_DECLARE_FINAL_TYPE(TestEnvironment, test_environment, TEST, ENVIRONMENT, GObject)

struct _TestEnvironment
{
    GObject      parent_instance;
    GHashTable  *vars;
    GHashTable  *exports;   /* set of names marked for export */
};

enum {
    SIG_VARIABLE_CHANGED,
    N_SIGNALS
};

static guint env_signals[N_SIGNALS] = { 0, };

G_DEFINE_FINAL_TYPE(TestEnvironment, test_environment, G_TYPE_OBJECT)

static void
test_environment_finalize(GObject *object)
{
    TestEnvironment *self;

    self = TEST_ENVIRONMENT(object);
    g_hash_table_destroy(self->vars);
    g_hash_table_destroy(self->exports);

    G_OBJECT_CLASS(test_environment_parent_class)->finalize(object);
}

static void
test_environment_class_init(TestEnvironmentClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = test_environment_finalize;

    /**
     * TestEnvironment::variable-changed:
     * @self: the environment
     * @name: the variable name
     * @old_value: (nullable): the old value
     * @new_value: (nullable): the new value
     *
     * Emitted when a variable is set, changed, or unset.
     */
    env_signals[SIG_VARIABLE_CHANGED] =
        g_signal_new("variable-changed",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     0, NULL, NULL, NULL,
                     G_TYPE_NONE, 3,
                     G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
}

static void
test_environment_init(TestEnvironment *self)
{
    self->vars = g_hash_table_new_full(g_str_hash, g_str_equal,
                                        g_free, g_free);
    self->exports = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, NULL);
}

static TestEnvironment *
test_environment_new(void)
{
    return g_object_new(TEST_TYPE_ENVIRONMENT, NULL);
}

static void
test_environment_set(TestEnvironment *self,
                     const gchar     *name,
                     const gchar     *value)
{
    gchar *old_copy;
    const gchar *old_value;

    old_value = g_hash_table_lookup(self->vars, name);
    old_copy = g_strdup(old_value);

    g_hash_table_replace(self->vars, g_strdup(name), g_strdup(value));

    g_signal_emit(self, env_signals[SIG_VARIABLE_CHANGED], 0,
                  name, old_copy, value);
    g_free(old_copy);
}

static const gchar *
test_environment_get(TestEnvironment *self,
                     const gchar     *name)
{
    return g_hash_table_lookup(self->vars, name);
}

static void
test_environment_unset(TestEnvironment *self,
                       const gchar     *name)
{
    gchar *old_copy;
    const gchar *old_value;

    old_value = g_hash_table_lookup(self->vars, name);
    if (old_value == NULL)
        return;

    old_copy = g_strdup(old_value);

    g_hash_table_remove(self->vars, name);
    g_hash_table_remove(self->exports, name);

    g_signal_emit(self, env_signals[SIG_VARIABLE_CHANGED], 0,
                  name, old_copy, NULL);
    g_free(old_copy);
}

static void
test_environment_export(TestEnvironment *self,
                        const gchar     *name)
{
    g_hash_table_replace(self->exports, g_strdup(name),
                         GINT_TO_POINTER(1));
}

static gboolean
test_environment_is_exported(TestEnvironment *self,
                             const gchar     *name)
{
    return g_hash_table_contains(self->exports, name);
}

static void
collect_exported(gpointer key, gpointer value, gpointer user_data)
{
    GPtrArray *arr;

    (void)value;
    arr = user_data;
    g_ptr_array_add(arr, g_strdup((const gchar *)key));
}

static gchar **
test_environment_to_strv(TestEnvironment *self)
{
    GPtrArray *arr;
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    arr = g_ptr_array_new();

    g_hash_table_iter_init(&iter, self->vars);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        if (g_hash_table_contains(self->exports, key)) {
            g_ptr_array_add(arr,
                            g_strdup_printf("%s=%s",
                                            (const gchar *)key,
                                            (const gchar *)value));
        }
    }

    g_ptr_array_add(arr, NULL);
    return (gchar **)g_ptr_array_free(arr, FALSE);
}

/* --- Signal tracking helper --- */

typedef struct {
    gchar *name;
    gchar *old_value;
    gchar *new_value;
    gint   count;
} SignalData;

static void
on_variable_changed(TestEnvironment *env,
                    const gchar     *name,
                    const gchar     *old_value,
                    const gchar     *new_value,
                    gpointer         user_data)
{
    SignalData *data;

    (void)env;

    data = user_data;
    g_free(data->name);
    g_free(data->old_value);
    g_free(data->new_value);

    data->name      = g_strdup(name);
    data->old_value = g_strdup(old_value);
    data->new_value = g_strdup(new_value);
    data->count++;
}

/* --- Test cases --- */

static void
test_env_set_get(void)
{
    TestEnvironment *env;

    env = test_environment_new();

    test_environment_set(env, "FOO", "bar");
    g_assert_cmpstr(test_environment_get(env, "FOO"), ==, "bar");

    test_environment_set(env, "FOO", "baz");
    g_assert_cmpstr(test_environment_get(env, "FOO"), ==, "baz");

    g_assert_null(test_environment_get(env, "NONEXISTENT"));

    g_object_unref(env);
}

static void
test_env_unset(void)
{
    TestEnvironment *env;

    env = test_environment_new();

    test_environment_set(env, "FOO", "bar");
    g_assert_cmpstr(test_environment_get(env, "FOO"), ==, "bar");

    test_environment_unset(env, "FOO");
    g_assert_null(test_environment_get(env, "FOO"));

    /* Unsetting non-existent variable should not crash */
    test_environment_unset(env, "NONEXISTENT");

    g_object_unref(env);
}

static void
test_env_signal(void)
{
    TestEnvironment *env;
    SignalData data;

    memset(&data, 0, sizeof(data));

    env = test_environment_new();
    g_signal_connect(env, "variable-changed",
                     G_CALLBACK(on_variable_changed), &data);

    /* Set a new variable */
    test_environment_set(env, "FOO", "bar");
    g_assert_cmpint(data.count, ==, 1);
    g_assert_cmpstr(data.name, ==, "FOO");
    g_assert_null(data.old_value);
    g_assert_cmpstr(data.new_value, ==, "bar");

    /* Change the variable */
    test_environment_set(env, "FOO", "baz");
    g_assert_cmpint(data.count, ==, 2);
    g_assert_cmpstr(data.old_value, ==, "bar");
    g_assert_cmpstr(data.new_value, ==, "baz");

    /* Unset the variable */
    test_environment_unset(env, "FOO");
    g_assert_cmpint(data.count, ==, 3);
    g_assert_cmpstr(data.old_value, ==, "baz");
    g_assert_null(data.new_value);

    g_free(data.name);
    g_free(data.old_value);
    g_free(data.new_value);
    g_object_unref(env);
}

static void
test_env_export(void)
{
    TestEnvironment *env;

    env = test_environment_new();

    test_environment_set(env, "FOO", "bar");
    g_assert_false(test_environment_is_exported(env, "FOO"));

    test_environment_export(env, "FOO");
    g_assert_true(test_environment_is_exported(env, "FOO"));

    g_object_unref(env);
}

static void
test_env_to_strv(void)
{
    TestEnvironment *env;
    gchar **strv;

    env = test_environment_new();

    test_environment_set(env, "FOO", "bar");
    test_environment_set(env, "BAZ", "qux");
    test_environment_set(env, "HIDDEN", "secret");

    test_environment_export(env, "FOO");
    test_environment_export(env, "BAZ");
    /* HIDDEN is not exported */

    strv = test_environment_to_strv(env);
    g_assert_nonnull(strv);

    /* Should have exactly 2 entries (FOO and BAZ) */
    {
        gint count = 0;
        gchar **p;
        gboolean found_foo = FALSE;
        gboolean found_baz = FALSE;

        for (p = strv; *p != NULL; p++) {
            count++;
            if (g_str_has_prefix(*p, "FOO="))
                found_foo = TRUE;
            if (g_str_has_prefix(*p, "BAZ="))
                found_baz = TRUE;
        }

        g_assert_cmpint(count, ==, 2);
        g_assert_true(found_foo);
        g_assert_true(found_baz);
    }

    g_strfreev(strv);
    g_object_unref(env);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/environment/set-get",    test_env_set_get);
    g_test_add_func("/environment/unset",      test_env_unset);
    g_test_add_func("/environment/signal",     test_env_signal);
    g_test_add_func("/environment/export",     test_env_export);
    g_test_add_func("/environment/to-strv",    test_env_to_strv);

    return g_test_run();
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-environment.c - Shell environment variable management */

#define BACON_COMPILATION
#include "bacon-environment.h"

#include <string.h>

/**
 * SECTION:bacon-environment
 * @title: BaconEnvironment
 * @short_description: Environment variable management with change tracking
 *
 * #BaconEnvironment maintains the shell's set of environment variables,
 * providing change-notification via the #BaconEnvironment::variable-changed
 * signal and fine-grained export control so that only selected variables
 * are passed to child processes.
 */

typedef struct _BaconEnvironmentPrivate BaconEnvironmentPrivate;

struct _BaconEnvironmentPrivate
{
    /* All variables: name -> value (both gchar*, owned) */
    GHashTable *vars;

    /* Exported names: name -> GINT_TO_POINTER(1) */
    GHashTable *exports;
};

struct _BaconEnvironment
{
    GObject parent_instance;
};

enum
{
    SIGNAL_VARIABLE_CHANGED,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconEnvironment, bacon_environment, G_TYPE_OBJECT)

static void
bacon_environment_finalize(GObject *object)
{
    BaconEnvironmentPrivate *priv;

    priv = bacon_environment_get_instance_private(BACON_ENVIRONMENT(object));

    g_hash_table_destroy(priv->vars);
    g_hash_table_destroy(priv->exports);

    G_OBJECT_CLASS(bacon_environment_parent_class)->finalize(object);
}

static void
bacon_environment_class_init(BaconEnvironmentClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = bacon_environment_finalize;

    /**
     * BaconEnvironment::variable-changed:
     * @self: the environment
     * @name: the variable name
     * @old_value: (nullable): the previous value, or %NULL
     * @new_value: (nullable): the new value, or %NULL if unset
     *
     * Emitted whenever a variable is set or unset.
     */
    signals[SIGNAL_VARIABLE_CHANGED] =
        g_signal_new("variable-changed",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 3,
                      G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
}

static void
bacon_environment_init(BaconEnvironment *self)
{
    BaconEnvironmentPrivate *priv;
    gchar **envp;
    gchar **p;

    priv = bacon_environment_get_instance_private(self);

    priv->vars = g_hash_table_new_full(g_str_hash, g_str_equal,
                                        g_free, g_free);
    priv->exports = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, NULL);

    /* Import the current process environment */
    envp = g_get_environ();
    for (p = envp; p != NULL && *p != NULL; p++) {
        const gchar *eq;

        eq = strchr(*p, '=');
        if (eq != NULL) {
            gchar *name;

            name = g_strndup(*p, (gsize)(eq - *p));
            g_hash_table_replace(priv->vars, name, g_strdup(eq + 1));
            /* All inherited variables are considered exported */
            g_hash_table_replace(priv->exports,
                                 g_strdup(name), GINT_TO_POINTER(1));
        }
    }
    g_strfreev(envp);
}

BaconEnvironment *
bacon_environment_new(void)
{
    return g_object_new(BACON_TYPE_ENVIRONMENT, NULL);
}

const gchar *
bacon_environment_get(BaconEnvironment *self,
                      const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    return g_hash_table_lookup(priv->vars, name);
}

void
bacon_environment_set(BaconEnvironment *self,
                      const gchar     *name,
                      const gchar     *value)
{
    BaconEnvironmentPrivate *priv;
    gchar *old_value;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_environment_get_instance_private(self);

    old_value = g_strdup(g_hash_table_lookup(priv->vars, name));
    g_hash_table_replace(priv->vars, g_strdup(name), g_strdup(value));

    g_signal_emit(self, signals[SIGNAL_VARIABLE_CHANGED], 0,
                  name, old_value, value);

    g_free(old_value);
}

void
bacon_environment_unset(BaconEnvironment *self,
                        const gchar     *name)
{
    BaconEnvironmentPrivate *priv;
    gchar *old_value;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);

    priv = bacon_environment_get_instance_private(self);

    old_value = g_strdup(g_hash_table_lookup(priv->vars, name));

    g_hash_table_remove(priv->vars, name);
    g_hash_table_remove(priv->exports, name);

    if (old_value != NULL) {
        g_signal_emit(self, signals[SIGNAL_VARIABLE_CHANGED], 0,
                      name, old_value, NULL);
    }

    g_free(old_value);
}

void
bacon_environment_export(BaconEnvironment *self,
                         const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);

    priv = bacon_environment_get_instance_private(self);

    g_hash_table_replace(priv->exports, g_strdup(name),
                          GINT_TO_POINTER(1));
}

void
bacon_environment_unexport(BaconEnvironment *self,
                           const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);

    priv = bacon_environment_get_instance_private(self);

    g_hash_table_remove(priv->exports, name);
}

gboolean
bacon_environment_is_exported(BaconEnvironment *self,
                              const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), FALSE);
    g_return_val_if_fail(name != NULL, FALSE);

    priv = bacon_environment_get_instance_private(self);

    return g_hash_table_contains(priv->exports, name);
}

gchar **
bacon_environment_get_environ(BaconEnvironment *self)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *result;
    GHashTableIter iter;
    gpointer key, value;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);

    priv = bacon_environment_get_instance_private(self);

    result = g_ptr_array_new();

    g_hash_table_iter_init(&iter, priv->vars);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const gchar *name = key;
        const gchar *val = value;

        if (g_hash_table_contains(priv->exports, name)) {
            g_ptr_array_add(result, g_strdup_printf("%s=%s", name, val));
        }
    }

    g_ptr_array_add(result, NULL);

    return (gchar **)g_ptr_array_free(result, FALSE);
}

gchar **
bacon_environment_to_strv(BaconEnvironment *self)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *result;
    GHashTableIter iter;
    gpointer key, value;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);

    priv = bacon_environment_get_instance_private(self);

    result = g_ptr_array_new();

    g_hash_table_iter_init(&iter, priv->vars);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const gchar *name = key;
        const gchar *val = value;

        g_ptr_array_add(result, g_strdup_printf("%s=%s", name, val));
    }

    g_ptr_array_add(result, NULL);

    return (gchar **)g_ptr_array_free(result, FALSE);
}

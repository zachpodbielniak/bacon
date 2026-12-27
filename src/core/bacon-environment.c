/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-environment.c - Shell environment variable management */

#define BACON_COMPILATION
#include "bacon-environment.h"
#include "bacon-subshell-private.h"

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

/* Forward declarations for destroy helpers */
static void destroy_array_value(gpointer data);
static void destroy_assoc_value(gpointer data);

struct _BaconEnvironmentPrivate
{
    /* All variables: name -> value (both gchar*, owned) */
    GHashTable *vars;

    /* Exported names: name -> GINT_TO_POINTER(1) */
    GHashTable *exports;

    /* Names with the integer attribute: name -> GINT_TO_POINTER(1) */
    GHashTable *integers;

    /* Indexed arrays: name -> GPtrArray of gchar* */
    GHashTable *arrays;

    /* Associative arrays: name -> GHashTable of gchar*->gchar* */
    GHashTable *assoc_arrays;

    /* Namerefs (declare -n): name -> target variable name (both gchar*,
     * owned).  A nameref does not hold a value of its own; reads and
     * writes through it are redirected to its target. */
    GHashTable *namerefs;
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
destroy_array_value(gpointer data)
{
    GPtrArray *arr = data;

    g_ptr_array_unref(arr);
}

static void
destroy_assoc_value(gpointer data)
{
    GHashTable *ht = data;

    g_hash_table_destroy(ht);
}

static void
bacon_environment_finalize(GObject *object)
{
    BaconEnvironmentPrivate *priv;

    priv = bacon_environment_get_instance_private(BACON_ENVIRONMENT(object));

    g_hash_table_destroy(priv->vars);
    g_hash_table_destroy(priv->exports);
    g_hash_table_destroy(priv->integers);
    g_hash_table_destroy(priv->arrays);
    g_hash_table_destroy(priv->assoc_arrays);
    g_hash_table_destroy(priv->namerefs);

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
    priv->integers = g_hash_table_new_full(g_str_hash, g_str_equal,
                                            g_free, NULL);
    priv->arrays = g_hash_table_new_full(g_str_hash, g_str_equal,
                                          g_free, destroy_array_value);
    priv->assoc_arrays = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                g_free, destroy_assoc_value);
    priv->namerefs = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_free);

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
    const gchar *resolved;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    /*
     * Resolve nameref chains: if @name is a nameref, follow its target
     * (and any further namerefs) until a non-nameref variable is reached.
     * A cycle (r->s, s->r) is bounded by a hard iteration cap so it
     * cannot loop forever; the last reachable name is looked up.
     *
     * Most lookups are not namerefs.  The table is empty until someone
     * runs `declare -n`, and skipping the hop loop avoids a hash probe
     * on every $VAR in a tight loop.
     */
    resolved = name;
    if (g_hash_table_size(priv->namerefs) > 0) {
        gint hops;
        const gchar *target;

        for (hops = 0; hops < 64; hops++) {
            target = g_hash_table_lookup(priv->namerefs, resolved);
            if (target == NULL)
                break;
            resolved = target;
        }
    }

    return g_hash_table_lookup(priv->vars, resolved);
}

void
bacon_environment_set(BaconEnvironment *self,
                      const gchar     *name,
                      const gchar     *value)
{
    BaconEnvironmentPrivate *priv;
    gchar *old_value;
    const gchar *resolved;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_environment_get_instance_private(self);

    /* Writes through a nameref redirect to the target variable. */
    resolved = name;
    if (g_hash_table_size(priv->namerefs) > 0) {
        gint hops;
        const gchar *target;

        for (hops = 0; hops < 64; hops++) {
            target = g_hash_table_lookup(priv->namerefs, resolved);
            if (target == NULL)
                break;
            resolved = target;
        }
    }

    old_value = g_hash_table_lookup(priv->vars, resolved);

    /* Same value is a no-op: skip the two strdup's, the table replace,
     * and the variable-changed signal.  Loops that rewrite $i to the
     * same string used to pay this on every iteration. */
    if (old_value != NULL && strcmp(old_value, value) == 0)
        return;

    old_value = g_strdup(old_value);
    g_hash_table_replace(priv->vars, g_strdup(resolved), g_strdup(value));

    g_signal_emit(self, signals[SIGNAL_VARIABLE_CHANGED], 0,
                  resolved, old_value, value);

    g_free(old_value);
}

/* ---- Nameref (declare -n) API ---- */

gboolean
bacon_environment_is_nameref(BaconEnvironment *self,
                             const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), FALSE);
    g_return_val_if_fail(name != NULL, FALSE);

    priv = bacon_environment_get_instance_private(self);
    return g_hash_table_contains(priv->namerefs, name);
}

const gchar *
bacon_environment_get_nameref_target(BaconEnvironment *self,
                                     const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);
    return g_hash_table_lookup(priv->namerefs, name);
}

void
bacon_environment_set_nameref(BaconEnvironment *self,
                              const gchar     *name,
                              const gchar     *target)
{
    BaconEnvironmentPrivate *priv;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(target != NULL);

    priv = bacon_environment_get_instance_private(self);
    g_hash_table_replace(priv->namerefs, g_strdup(name), g_strdup(target));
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
    g_hash_table_remove(priv->integers, name);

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

void
bacon_environment_set_integer(BaconEnvironment *self, const gchar *name)
{
	BaconEnvironmentPrivate *priv;

	g_return_if_fail(BACON_IS_ENVIRONMENT(self));
	g_return_if_fail(name != NULL);

	priv = bacon_environment_get_instance_private(self);
	g_hash_table_add(priv->integers, g_strdup(name));
}

gboolean
bacon_environment_is_integer(BaconEnvironment *self, const gchar *name)
{
	BaconEnvironmentPrivate *priv;

	g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), FALSE);
	g_return_val_if_fail(name != NULL, FALSE);

	priv = bacon_environment_get_instance_private(self);
	return g_hash_table_contains(priv->integers, name);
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

/* ---- Indexed array API ---- */

void
bacon_environment_set_array(BaconEnvironment *self,
                             const gchar     *name,
                             GPtrArray       *values)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *copy;
    guint i;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(values != NULL);

    priv = bacon_environment_get_instance_private(self);

    copy = g_ptr_array_new_with_free_func(g_free);
    for (i = 0; i < values->len; i++) {
        g_ptr_array_add(copy,
                         g_strdup(g_ptr_array_index(values, i)));
    }

    g_hash_table_replace(priv->arrays, g_strdup(name), copy);
}

GPtrArray *
bacon_environment_get_array(BaconEnvironment *self,
                             const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    return g_hash_table_lookup(priv->arrays, name);
}

void
bacon_environment_set_array_element(BaconEnvironment *self,
                                     const gchar     *name,
                                     guint            index,
                                     const gchar     *value)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *arr;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_environment_get_instance_private(self);

    arr = g_hash_table_lookup(priv->arrays, name);
    if (arr == NULL) {
        arr = g_ptr_array_new_with_free_func(g_free);
        g_hash_table_replace(priv->arrays, g_strdup(name), arr);
    }

    /* Extend with empty strings if needed */
    while (arr->len <= index)
        g_ptr_array_add(arr, g_strdup(""));

    /* Replace the element */
    g_free(g_ptr_array_index(arr, index));
    arr->pdata[index] = g_strdup(value);
}

const gchar *
bacon_environment_get_array_element(BaconEnvironment *self,
                                     const gchar     *name,
                                     guint            index)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *arr;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    arr = g_hash_table_lookup(priv->arrays, name);
    if (arr == NULL || index >= arr->len)
        return NULL;

    return g_ptr_array_index(arr, index);
}

guint
bacon_environment_get_array_length(BaconEnvironment *self,
                                    const gchar     *name)
{
    BaconEnvironmentPrivate *priv;
    GPtrArray *arr;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), 0);
    g_return_val_if_fail(name != NULL, 0);

    priv = bacon_environment_get_instance_private(self);

    arr = g_hash_table_lookup(priv->arrays, name);
    if (arr == NULL)
        return 0;

    return arr->len;
}

gboolean
bacon_environment_unset_array(BaconEnvironment *self, const gchar *name)
{
	BaconEnvironmentPrivate *priv;
	gboolean indexed;

	g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), FALSE);
	g_return_val_if_fail(name != NULL, FALSE);

	priv = bacon_environment_get_instance_private(self);
	indexed = g_hash_table_remove(priv->arrays, name);
	g_hash_table_remove(priv->integers, name);
	return g_hash_table_remove(priv->assoc_arrays, name) || indexed;
}

void
bacon_environment_unset_array_element(BaconEnvironment *self,
                                      const gchar *name, guint index)
{
	BaconEnvironmentPrivate *priv;
	GPtrArray *arr;

	g_return_if_fail(BACON_IS_ENVIRONMENT(self));
	g_return_if_fail(name != NULL);

	priv = bacon_environment_get_instance_private(self);
	arr = g_hash_table_lookup(priv->arrays, name);
	if (arr == NULL || index >= arr->len)
		return;

	g_clear_pointer(&arr->pdata[index], g_free);
	/* a[-1] is the last element there is */
	while (arr->len > 0 && arr->pdata[arr->len - 1] == NULL)
		g_ptr_array_set_size(arr, (gint)arr->len - 1);
}

void
bacon_environment_unset_assoc_element(BaconEnvironment *self,
                                      const gchar *name, const gchar *key)
{
	BaconEnvironmentPrivate *priv;
	GHashTable *ht;

	g_return_if_fail(BACON_IS_ENVIRONMENT(self));
	g_return_if_fail(name != NULL);
	g_return_if_fail(key != NULL);

	priv = bacon_environment_get_instance_private(self);
	ht = g_hash_table_lookup(priv->assoc_arrays, name);
	if (ht != NULL)
		g_hash_table_remove(ht, key);
}

/* ---- Associative array API ---- */

void
bacon_environment_set_assoc(BaconEnvironment *self,
                             const gchar     *name,
                             GHashTable      *values)
{
    BaconEnvironmentPrivate *priv;
    GHashTable *copy;
    GHashTableIter iter;
    gpointer k, v;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(values != NULL);

    priv = bacon_environment_get_instance_private(self);

    copy = g_hash_table_new_full(g_str_hash, g_str_equal,
                                  g_free, g_free);
    g_hash_table_iter_init(&iter, values);
    while (g_hash_table_iter_next(&iter, &k, &v))
        g_hash_table_replace(copy, g_strdup(k), g_strdup(v));

    g_hash_table_replace(priv->assoc_arrays, g_strdup(name), copy);
}

GHashTable *
bacon_environment_get_assoc(BaconEnvironment *self,
                             const gchar     *name)
{
    BaconEnvironmentPrivate *priv;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    return g_hash_table_lookup(priv->assoc_arrays, name);
}

void
bacon_environment_set_assoc_element(BaconEnvironment *self,
                                     const gchar     *name,
                                     const gchar     *key,
                                     const gchar     *value)
{
    BaconEnvironmentPrivate *priv;
    GHashTable *ht;

    g_return_if_fail(BACON_IS_ENVIRONMENT(self));
    g_return_if_fail(name != NULL);
    g_return_if_fail(key != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_environment_get_instance_private(self);

    ht = g_hash_table_lookup(priv->assoc_arrays, name);
    if (ht == NULL) {
        ht = g_hash_table_new_full(g_str_hash, g_str_equal,
                                    g_free, g_free);
        g_hash_table_replace(priv->assoc_arrays, g_strdup(name), ht);
    }

    g_hash_table_replace(ht, g_strdup(key), g_strdup(value));
}

const gchar *
bacon_environment_get_assoc_element(BaconEnvironment *self,
                                     const gchar     *name,
                                     const gchar     *key)
{
    BaconEnvironmentPrivate *priv;
    GHashTable *ht;

    g_return_val_if_fail(BACON_IS_ENVIRONMENT(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);
    g_return_val_if_fail(key != NULL, NULL);

    priv = bacon_environment_get_instance_private(self);

    ht = g_hash_table_lookup(priv->assoc_arrays, name);
    if (ht == NULL)
        return NULL;

    return g_hash_table_lookup(ht, key);
}

/* ---- State, for a copy of the shell in another process ---- */

GVariant *
bacon_environment_save_state(BaconEnvironment *self)
{
	BaconEnvironmentPrivate *priv = bacon_environment_get_instance_private(self);
	GVariantBuilder arrays;
	GVariantBuilder maps;
	GHashTableIter iter;
	gpointer key;
	gpointer value;

	g_variant_builder_init(&arrays, G_VARIANT_TYPE("a(ayamay)"));
	g_hash_table_iter_init(&iter, priv->arrays);
	while (g_hash_table_iter_next(&iter, &key, &value)) {
		GPtrArray *array = value;
		GVariantBuilder elements;
		guint i;

		/* An element that is not set is not an empty one. */
		g_variant_builder_init(&elements, G_VARIANT_TYPE("amay"));
		for (i = 0; i < array->len; i++)
			g_variant_builder_add(&elements, "m^ay", g_ptr_array_index(array, i));
		g_variant_builder_add(&arrays, "(^ayamay)", key, &elements);
	}

	g_variant_builder_init(&maps, G_VARIANT_TYPE("a(aya(ayay))"));
	g_hash_table_iter_init(&iter, priv->assoc_arrays);
	while (g_hash_table_iter_next(&iter, &key, &value))
		g_variant_builder_add(&maps, "(^ay@a(ayay))", key, bacon_state_from_table(value));

	return g_variant_new("(@a(ayay)@aay@aaya(ayamay)a(aya(ayay))@a(ayay))",
	                     bacon_state_from_table(priv->vars),
	                     bacon_state_from_names(priv->exports),
	                     bacon_state_from_names(priv->integers),
	                     &arrays, &maps,
	                     bacon_state_from_table(priv->namerefs));
}

/* Replaces what was imported from the process.  No signal is emitted: nothing
 * changes, the variables are where they were. */
void
bacon_environment_restore_state(BaconEnvironment *self, GVariant *state)
{
	BaconEnvironmentPrivate *priv = bacon_environment_get_instance_private(self);
	g_autoptr(GVariant) vars = NULL;
	g_autoptr(GVariant) exports = NULL;
	g_autoptr(GVariant) integers = NULL;
	g_autoptr(GVariant) namerefs = NULL;
	g_autoptr(GVariantIter) arrays = NULL;
	g_autoptr(GVariantIter) maps = NULL;
	GVariantIter *elements;
	GVariant *table;
	gchar *name;

	g_variant_get(state, "(@a(ayay)@aay@aaya(ayamay)a(aya(ayay))@a(ayay))",
	              &vars, &exports, &integers, &arrays, &maps, &namerefs);
	bacon_state_to_table(vars, priv->vars);
	bacon_state_to_names(exports, priv->exports);
	bacon_state_to_names(integers, priv->integers);
	bacon_state_to_table(namerefs, priv->namerefs);

	while (g_variant_iter_next(arrays, "(^ayamay)", &name, &elements)) {
		GPtrArray *array = g_ptr_array_new_with_free_func(g_free);
		gchar *element;

		while (g_variant_iter_next(elements, "m^ay", &element))
			g_ptr_array_add(array, element);
		g_variant_iter_free(elements);
		g_hash_table_replace(priv->arrays, name, array);
	}
	while (g_variant_iter_next(maps, "(^ay@a(ayay))", &name, &table)) {
		GHashTable *map = g_hash_table_new_full(g_str_hash, g_str_equal,
		                                        g_free, g_free);

		bacon_state_to_table(table, map);
		g_variant_unref(table);
		g_hash_table_replace(priv->assoc_arrays, name, map);
	}
}

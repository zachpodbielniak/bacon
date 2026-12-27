/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-environment.h - Shell environment variable management */

#ifndef BACON_ENVIRONMENT_H
#define BACON_ENVIRONMENT_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_ENVIRONMENT (bacon_environment_get_type())

G_DECLARE_FINAL_TYPE(BaconEnvironment, bacon_environment, BACON, ENVIRONMENT, GObject)

/**
 * bacon_environment_new:
 *
 * Creates a new #BaconEnvironment initialised from the current
 * process environment (via g_get_environ()).
 *
 * Returns: (transfer full): a new #BaconEnvironment
 */
BaconEnvironment *bacon_environment_new (void);

/**
 * bacon_environment_get:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Retrieves the value of the environment variable @name.
 *
 * Returns: (transfer none) (nullable): the value string, or %NULL
 *     if the variable is not set
 */
const gchar *bacon_environment_get (BaconEnvironment *self,
                                    const gchar     *name);

/**
 * bacon_environment_set:
 * @self: a #BaconEnvironment
 * @name: the variable name
 * @value: the value to set
 *
 * Sets the environment variable @name to @value.  The
 * #BaconEnvironment::variable-changed signal is emitted, unless
 * @value is already the current value.
 */
void bacon_environment_set (BaconEnvironment *self,
                            const gchar     *name,
                            const gchar     *value);

/**
 * bacon_environment_unset:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Removes the environment variable @name.  The
 * #BaconEnvironment::variable-changed signal is emitted with a
 * %NULL new value.
 */
void bacon_environment_unset (BaconEnvironment *self,
                              const gchar     *name);

/**
 * bacon_environment_export:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Marks @name as exported so it will appear in the environment
 * passed to child processes via bacon_environment_get_environ().
 */
void bacon_environment_export (BaconEnvironment *self,
                               const gchar     *name);

/**
 * bacon_environment_unexport:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Removes the export flag from @name.  The variable remains set
 * but will not appear in child-process environments.
 */
void bacon_environment_unexport (BaconEnvironment *self,
                                 const gchar     *name);

/**
 * bacon_environment_is_exported:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Tests whether @name is marked for export.
 *
 * Returns: %TRUE if @name is exported
 */
gboolean bacon_environment_is_exported (BaconEnvironment *self,
                                        const gchar     *name);

/**
 * bacon_environment_set_integer:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Gives @name the integer attribute, as `declare -i` does: what a script
 * assigns to it is evaluated as an arithmetic expression.  Unsetting the
 * variable takes the attribute away.
 *
 * Since: 0.5.0
 */
void bacon_environment_set_integer (BaconEnvironment *self,
                                    const gchar      *name);

/**
 * bacon_environment_is_integer:
 * @self: a #BaconEnvironment
 * @name: the variable name
 *
 * Tests whether @name has the integer attribute.
 *
 * Returns: %TRUE if it does
 *
 * Since: 0.5.0
 */
gboolean bacon_environment_is_integer (BaconEnvironment *self,
                                       const gchar      *name);

/**
 * bacon_environment_get_environ:
 * @self: a #BaconEnvironment
 *
 * Returns a %NULL-terminated string array of KEY=VALUE pairs for
 * all exported variables, suitable for use with g_spawn_async()
 * or similar APIs.
 *
 * Returns: (transfer full) (array zero-terminated=1): a newly
 *     allocated environment array.  Free with g_strfreev().
 */
gchar **bacon_environment_get_environ (BaconEnvironment *self);

/**
 * bacon_environment_to_strv:
 * @self: a #BaconEnvironment
 *
 * Returns a %NULL-terminated string array of KEY=VALUE pairs for
 * all variables (exported and non-exported).
 *
 * Returns: (transfer full) (array zero-terminated=1): a newly
 *     allocated array.  Free with g_strfreev().
 */
gchar **bacon_environment_to_strv (BaconEnvironment *self);

/* ---- Nameref (declare -n) API ---- */

gboolean     bacon_environment_is_nameref         (BaconEnvironment *self,
                                                   const gchar     *name);
const gchar *bacon_environment_get_nameref_target (BaconEnvironment *self,
                                                   const gchar     *name);
void         bacon_environment_set_nameref        (BaconEnvironment *self,
                                                   const gchar     *name,
                                                   const gchar     *target);

/* ---- Indexed array API ---- */

/**
 * bacon_environment_set_array:
 * @self: a #BaconEnvironment
 * @name: the array name
 * @values: (transfer none): a #GPtrArray of strings to copy
 *
 * Replaces the indexed array @name with a copy of @values.
 */
void bacon_environment_set_array (BaconEnvironment *self,
                                   const gchar     *name,
                                   GPtrArray       *values);

/**
 * bacon_environment_get_array:
 * @self: a #BaconEnvironment
 * @name: the array name
 *
 * Returns: (transfer none) (nullable): the #GPtrArray for @name,
 *     or %NULL if no such array exists
 */
GPtrArray *bacon_environment_get_array (BaconEnvironment *self,
                                        const gchar     *name);

/**
 * bacon_environment_set_array_element:
 * @self: a #BaconEnvironment
 * @name: the array name
 * @index: the element index
 * @value: the value to set
 *
 * Sets element @index of array @name to @value.  The array is
 * created if it does not exist and extended with empty strings
 * if @index is beyond its current length.
 */
void bacon_environment_set_array_element (BaconEnvironment *self,
                                           const gchar     *name,
                                           guint            index,
                                           const gchar     *value);

/**
 * bacon_environment_get_array_element:
 * @self: a #BaconEnvironment
 * @name: the array name
 * @index: the element index
 *
 * Returns: (transfer none) (nullable): the element at @index,
 *     or %NULL if the array does not exist or @index is out of range
 */
const gchar *bacon_environment_get_array_element (BaconEnvironment *self,
                                                    const gchar     *name,
                                                    guint            index);

/**
 * bacon_environment_get_array_length:
 * @self: a #BaconEnvironment
 * @name: the array name
 *
 * Returns: the number of elements in the array, or 0 if it
 *     does not exist
 */
guint bacon_environment_get_array_length (BaconEnvironment *self,
                                           const gchar     *name);

/**
 * bacon_environment_unset_array:
 * @self: a #BaconEnvironment
 * @name: the name of an indexed or associative array
 *
 * Removes the array @name with all its elements.
 *
 * Returns: %TRUE if there was one
 */
gboolean bacon_environment_unset_array (BaconEnvironment *self,
                                        const gchar     *name);

/**
 * bacon_environment_unset_array_element:
 * @self: a #BaconEnvironment
 * @name: the array name
 * @index: the element index
 *
 * Removes one element.  The others keep their indices, so inside the array
 * a %NULL is left in its place.
 */
void bacon_environment_unset_array_element (BaconEnvironment *self,
                                            const gchar     *name,
                                            guint            index);

/**
 * bacon_environment_unset_assoc_element:
 * @self: a #BaconEnvironment
 * @name: the associative array name
 * @key: the key
 *
 * Removes the entry @key from the associative array @name.
 */
void bacon_environment_unset_assoc_element (BaconEnvironment *self,
                                            const gchar     *name,
                                            const gchar     *key);

/* ---- Associative array API ---- */

/**
 * bacon_environment_set_assoc:
 * @self: a #BaconEnvironment
 * @name: the associative array name
 * @values: (transfer none): a #GHashTable of string->string to copy
 *
 * Replaces the associative array @name with a copy of @values.
 */
void bacon_environment_set_assoc (BaconEnvironment *self,
                                   const gchar     *name,
                                   GHashTable      *values);

/**
 * bacon_environment_get_assoc:
 * @self: a #BaconEnvironment
 * @name: the associative array name
 *
 * Returns: (transfer none) (nullable): the #GHashTable for @name,
 *     or %NULL if no such associative array exists
 */
GHashTable *bacon_environment_get_assoc (BaconEnvironment *self,
                                          const gchar     *name);

/**
 * bacon_environment_set_assoc_element:
 * @self: a #BaconEnvironment
 * @name: the associative array name
 * @key: the key
 * @value: the value to set
 *
 * Sets the entry @key in associative array @name to @value.
 * The associative array is created if it does not exist.
 */
void bacon_environment_set_assoc_element (BaconEnvironment *self,
                                           const gchar     *name,
                                           const gchar     *key,
                                           const gchar     *value);

/**
 * bacon_environment_get_assoc_element:
 * @self: a #BaconEnvironment
 * @name: the associative array name
 * @key: the key
 *
 * Returns: (transfer none) (nullable): the value for @key,
 *     or %NULL if the associative array does not exist or
 *     @key is not set
 */
const gchar *bacon_environment_get_assoc_element (BaconEnvironment *self,
                                                    const gchar     *name,
                                                    const gchar     *key);

G_END_DECLS

#endif /* BACON_ENVIRONMENT_H */

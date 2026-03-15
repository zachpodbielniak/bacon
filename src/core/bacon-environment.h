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
 * #BaconEnvironment::variable-changed signal is emitted.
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

G_END_DECLS

#endif /* BACON_ENVIRONMENT_H */

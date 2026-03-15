/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-environment.h - Shell environment variable management */

#ifndef CRSH_ENVIRONMENT_H
#define CRSH_ENVIRONMENT_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_ENVIRONMENT (crsh_environment_get_type())

G_DECLARE_FINAL_TYPE(CrshEnvironment, crsh_environment, CRSH, ENVIRONMENT, GObject)

/**
 * crsh_environment_new:
 *
 * Creates a new #CrshEnvironment initialised from the current
 * process environment (via g_get_environ()).
 *
 * Returns: (transfer full): a new #CrshEnvironment
 */
CrshEnvironment *crsh_environment_new (void);

/**
 * crsh_environment_get:
 * @self: a #CrshEnvironment
 * @name: the variable name
 *
 * Retrieves the value of the environment variable @name.
 *
 * Returns: (transfer none) (nullable): the value string, or %NULL
 *     if the variable is not set
 */
const gchar *crsh_environment_get (CrshEnvironment *self,
                                    const gchar     *name);

/**
 * crsh_environment_set:
 * @self: a #CrshEnvironment
 * @name: the variable name
 * @value: the value to set
 *
 * Sets the environment variable @name to @value.  The
 * #CrshEnvironment::variable-changed signal is emitted.
 */
void crsh_environment_set (CrshEnvironment *self,
                            const gchar     *name,
                            const gchar     *value);

/**
 * crsh_environment_unset:
 * @self: a #CrshEnvironment
 * @name: the variable name
 *
 * Removes the environment variable @name.  The
 * #CrshEnvironment::variable-changed signal is emitted with a
 * %NULL new value.
 */
void crsh_environment_unset (CrshEnvironment *self,
                              const gchar     *name);

/**
 * crsh_environment_export:
 * @self: a #CrshEnvironment
 * @name: the variable name
 *
 * Marks @name as exported so it will appear in the environment
 * passed to child processes via crsh_environment_get_environ().
 */
void crsh_environment_export (CrshEnvironment *self,
                               const gchar     *name);

/**
 * crsh_environment_unexport:
 * @self: a #CrshEnvironment
 * @name: the variable name
 *
 * Removes the export flag from @name.  The variable remains set
 * but will not appear in child-process environments.
 */
void crsh_environment_unexport (CrshEnvironment *self,
                                 const gchar     *name);

/**
 * crsh_environment_is_exported:
 * @self: a #CrshEnvironment
 * @name: the variable name
 *
 * Tests whether @name is marked for export.
 *
 * Returns: %TRUE if @name is exported
 */
gboolean crsh_environment_is_exported (CrshEnvironment *self,
                                        const gchar     *name);

/**
 * crsh_environment_get_environ:
 * @self: a #CrshEnvironment
 *
 * Returns a %NULL-terminated string array of KEY=VALUE pairs for
 * all exported variables, suitable for use with g_spawn_async()
 * or similar APIs.
 *
 * Returns: (transfer full) (array zero-terminated=1): a newly
 *     allocated environment array.  Free with g_strfreev().
 */
gchar **crsh_environment_get_environ (CrshEnvironment *self);

/**
 * crsh_environment_to_strv:
 * @self: a #CrshEnvironment
 *
 * Returns a %NULL-terminated string array of KEY=VALUE pairs for
 * all variables (exported and non-exported).
 *
 * Returns: (transfer full) (array zero-terminated=1): a newly
 *     allocated array.  Free with g_strfreev().
 */
gchar **crsh_environment_to_strv (CrshEnvironment *self);

G_END_DECLS

#endif /* CRSH_ENVIRONMENT_H */

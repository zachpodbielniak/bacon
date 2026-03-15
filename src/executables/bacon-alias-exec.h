/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-alias-exec.h - Alias expansion executable */

#ifndef BACON_ALIAS_EXEC_H
#define BACON_ALIAS_EXEC_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_ALIAS_EXEC (bacon_alias_exec_get_type())

G_DECLARE_FINAL_TYPE(BaconAliasExec, bacon_alias_exec, BACON, ALIAS_EXEC, GObject)

/**
 * bacon_alias_exec_new:
 * @name: the alias name
 * @expansion: the alias expansion text
 *
 * Creates a new #BaconAliasExec that expands the alias and
 * re-executes the resulting command.
 *
 * Returns: (transfer full): a new #BaconAliasExec
 */
BaconAliasExec *bacon_alias_exec_new (const gchar *name,
                                     const gchar *expansion);

/**
 * bacon_alias_exec_get_alias_name:
 * @self: a #BaconAliasExec
 *
 * Returns: (transfer none): the alias name
 */
const gchar *bacon_alias_exec_get_alias_name (BaconAliasExec *self);

/**
 * bacon_alias_exec_get_expansion:
 * @self: a #BaconAliasExec
 *
 * Returns: (transfer none): the alias expansion text
 */
const gchar *bacon_alias_exec_get_expansion (BaconAliasExec *self);

G_END_DECLS

#endif /* BACON_ALIAS_EXEC_H */

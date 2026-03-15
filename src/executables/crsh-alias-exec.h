/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-alias-exec.h - Alias expansion executable */

#ifndef CRSH_ALIAS_EXEC_H
#define CRSH_ALIAS_EXEC_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_ALIAS_EXEC (crsh_alias_exec_get_type())

G_DECLARE_FINAL_TYPE(CrshAliasExec, crsh_alias_exec, CRSH, ALIAS_EXEC, GObject)

/**
 * crsh_alias_exec_new:
 * @name: the alias name
 * @expansion: the alias expansion text
 *
 * Creates a new #CrshAliasExec that expands the alias and
 * re-executes the resulting command.
 *
 * Returns: (transfer full): a new #CrshAliasExec
 */
CrshAliasExec *crsh_alias_exec_new (const gchar *name,
                                     const gchar *expansion);

/**
 * crsh_alias_exec_get_alias_name:
 * @self: a #CrshAliasExec
 *
 * Returns: (transfer none): the alias name
 */
const gchar *crsh_alias_exec_get_alias_name (CrshAliasExec *self);

/**
 * crsh_alias_exec_get_expansion:
 * @self: a #CrshAliasExec
 *
 * Returns: (transfer none): the alias expansion text
 */
const gchar *crsh_alias_exec_get_expansion (CrshAliasExec *self);

G_END_DECLS

#endif /* CRSH_ALIAS_EXEC_H */

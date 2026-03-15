/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-variable-hook.h - CrshVariableHook GInterface */

#ifndef CRSH_VARIABLE_HOOK_H
#define CRSH_VARIABLE_HOOK_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_VARIABLE_HOOK (crsh_variable_hook_get_type())

G_DECLARE_INTERFACE(CrshVariableHook, crsh_variable_hook, CRSH, VARIABLE_HOOK, GObject)

/**
 * CrshVariableHookInterface:
 * @parent_iface: the parent interface
 * @on_variable_changed: called when a shell variable is set or modified
 *
 * The virtual function table for the #CrshVariableHook interface.
 * Variable hooks are notified whenever a shell or environment variable
 * is created, modified, or deleted, enabling reactive behavior such
 * as updating the terminal title when TITLE changes.
 */
struct _CrshVariableHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_variable_changed) (CrshVariableHook *self,
                                 const gchar      *name,
                                 const gchar      *old_value,
                                 const gchar      *new_value);
};

/**
 * crsh_variable_hook_on_variable_changed:
 * @self: a #CrshVariableHook
 * @name: the variable name
 * @old_value: (nullable): the previous value, or %NULL if newly created
 * @new_value: (nullable): the new value, or %NULL if deleted
 *
 * Notifies the hook that a shell variable has changed. If @old_value
 * is %NULL the variable was just created; if @new_value is %NULL the
 * variable was deleted.
 */
void crsh_variable_hook_on_variable_changed (CrshVariableHook *self,
                                             const gchar      *name,
                                             const gchar      *old_value,
                                             const gchar      *new_value);

G_END_DECLS

#endif /* CRSH_VARIABLE_HOOK_H */

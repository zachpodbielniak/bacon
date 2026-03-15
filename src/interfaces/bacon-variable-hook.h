/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-variable-hook.h - BaconVariableHook GInterface */

#ifndef BACON_VARIABLE_HOOK_H
#define BACON_VARIABLE_HOOK_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_VARIABLE_HOOK (bacon_variable_hook_get_type())

G_DECLARE_INTERFACE(BaconVariableHook, bacon_variable_hook, BACON, VARIABLE_HOOK, GObject)

/**
 * BaconVariableHookInterface:
 * @parent_iface: the parent interface
 * @on_variable_changed: called when a shell variable is set or modified
 *
 * The virtual function table for the #BaconVariableHook interface.
 * Variable hooks are notified whenever a shell or environment variable
 * is created, modified, or deleted, enabling reactive behavior such
 * as updating the terminal title when TITLE changes.
 */
struct _BaconVariableHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_variable_changed) (BaconVariableHook *self,
                                 const gchar      *name,
                                 const gchar      *old_value,
                                 const gchar      *new_value);
};

/**
 * bacon_variable_hook_on_variable_changed:
 * @self: a #BaconVariableHook
 * @name: the variable name
 * @old_value: (nullable): the previous value, or %NULL if newly created
 * @new_value: (nullable): the new value, or %NULL if deleted
 *
 * Notifies the hook that a shell variable has changed. If @old_value
 * is %NULL the variable was just created; if @new_value is %NULL the
 * variable was deleted.
 */
void bacon_variable_hook_on_variable_changed (BaconVariableHook *self,
                                             const gchar      *name,
                                             const gchar      *old_value,
                                             const gchar      *new_value);

G_END_DECLS

#endif /* BACON_VARIABLE_HOOK_H */

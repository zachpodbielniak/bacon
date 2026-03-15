/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-variable-hook.c - CrshVariableHook GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-variable-hook.h"

/**
 * SECTION:crsh-variable-hook
 * @title: CrshVariableHook
 * @short_description: Interface for reacting to variable changes
 *
 * #CrshVariableHook is a GInterface for modules that need to respond
 * when shell or environment variables are created, modified, or
 * deleted. Implementations can enforce read-only variables, trigger
 * side effects (e.g., updating the terminal title), or synchronize
 * state with the environment.
 *
 * All registered variable hooks are notified in order whenever a
 * variable mutation occurs.
 */

G_DEFINE_INTERFACE(CrshVariableHook, crsh_variable_hook, G_TYPE_OBJECT)

static void
crsh_variable_hook_default_init(
    CrshVariableHookInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
crsh_variable_hook_on_variable_changed(
    CrshVariableHook *self,
    const gchar      *name,
    const gchar      *old_value,
    const gchar      *new_value
){
    CrshVariableHookInterface *iface;

    g_return_if_fail(CRSH_IS_VARIABLE_HOOK(self));
    g_return_if_fail(name != NULL);

    iface = CRSH_VARIABLE_HOOK_GET_IFACE(self);
    g_return_if_fail(iface->on_variable_changed != NULL);

    iface->on_variable_changed(self, name, old_value, new_value);
}

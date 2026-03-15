/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-variable-hook.c - BaconVariableHook GInterface implementation */

#define BACON_COMPILATION
#include "bacon-variable-hook.h"

/**
 * SECTION:bacon-variable-hook
 * @title: BaconVariableHook
 * @short_description: Interface for reacting to variable changes
 *
 * #BaconVariableHook is a GInterface for modules that need to respond
 * when shell or environment variables are created, modified, or
 * deleted. Implementations can enforce read-only variables, trigger
 * side effects (e.g., updating the terminal title), or synchronize
 * state with the environment.
 *
 * All registered variable hooks are notified in order whenever a
 * variable mutation occurs.
 */

G_DEFINE_INTERFACE(BaconVariableHook, bacon_variable_hook, G_TYPE_OBJECT)

static void
bacon_variable_hook_default_init(
    BaconVariableHookInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
bacon_variable_hook_on_variable_changed(
    BaconVariableHook *self,
    const gchar      *name,
    const gchar      *old_value,
    const gchar      *new_value
){
    BaconVariableHookInterface *iface;

    g_return_if_fail(BACON_IS_VARIABLE_HOOK(self));
    g_return_if_fail(name != NULL);

    iface = BACON_VARIABLE_HOOK_GET_IFACE(self);
    g_return_if_fail(iface->on_variable_changed != NULL);

    iface->on_variable_changed(self, name, old_value, new_value);
}

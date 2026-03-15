/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-directory-hook.c - BaconDirectoryHook GInterface implementation */

#define BACON_COMPILATION
#include "bacon-directory-hook.h"

/**
 * SECTION:bacon-directory-hook
 * @title: BaconDirectoryHook
 * @short_description: Interface for reacting to directory changes
 *
 * #BaconDirectoryHook is a GInterface for modules that need to respond
 * when the shell's current working directory changes. Implementations
 * can load `.env` files, activate project-specific settings, update
 * prompt segments, or perform any directory-dependent setup.
 *
 * All registered directory hooks are notified in order whenever a
 * directory change occurs (e.g., via the `cd` builtin).
 */

G_DEFINE_INTERFACE(BaconDirectoryHook, bacon_directory_hook, G_TYPE_OBJECT)

static void
bacon_directory_hook_default_init(
    BaconDirectoryHookInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
bacon_directory_hook_on_directory_changed(
    BaconDirectoryHook *self,
    const gchar       *old_path,
    const gchar       *new_path
){
    BaconDirectoryHookInterface *iface;

    g_return_if_fail(BACON_IS_DIRECTORY_HOOK(self));
    g_return_if_fail(old_path != NULL);
    g_return_if_fail(new_path != NULL);

    iface = BACON_DIRECTORY_HOOK_GET_IFACE(self);
    g_return_if_fail(iface->on_directory_changed != NULL);

    iface->on_directory_changed(self, old_path, new_path);
}

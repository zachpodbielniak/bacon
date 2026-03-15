/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-directory-hook.h - BaconDirectoryHook GInterface */

#ifndef BACON_DIRECTORY_HOOK_H
#define BACON_DIRECTORY_HOOK_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_DIRECTORY_HOOK (bacon_directory_hook_get_type())

G_DECLARE_INTERFACE(BaconDirectoryHook, bacon_directory_hook, BACON, DIRECTORY_HOOK, GObject)

/**
 * BaconDirectoryHookInterface:
 * @parent_iface: the parent interface
 * @on_directory_changed: called when the working directory changes
 *
 * The virtual function table for the #BaconDirectoryHook interface.
 * Directory hooks are notified whenever the shell's current working
 * directory changes, enabling features like auto-env loading,
 * project detection, or directory-specific configuration.
 */
struct _BaconDirectoryHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_directory_changed) (BaconDirectoryHook *self,
                                  const gchar       *old_path,
                                  const gchar       *new_path);
};

/**
 * bacon_directory_hook_on_directory_changed:
 * @self: a #BaconDirectoryHook
 * @old_path: the previous working directory path
 * @new_path: the new working directory path
 *
 * Notifies the hook that the shell's working directory has changed
 * from @old_path to @new_path. Implementations can use this to
 * load per-directory configuration, activate virtual environments,
 * or update internal state.
 */
void bacon_directory_hook_on_directory_changed (BaconDirectoryHook *self,
                                               const gchar       *old_path,
                                               const gchar       *new_path);

G_END_DECLS

#endif /* BACON_DIRECTORY_HOOK_H */

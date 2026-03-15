/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-directory-hook.h - CrshDirectoryHook GInterface */

#ifndef CRSH_DIRECTORY_HOOK_H
#define CRSH_DIRECTORY_HOOK_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_DIRECTORY_HOOK (crsh_directory_hook_get_type())

G_DECLARE_INTERFACE(CrshDirectoryHook, crsh_directory_hook, CRSH, DIRECTORY_HOOK, GObject)

/**
 * CrshDirectoryHookInterface:
 * @parent_iface: the parent interface
 * @on_directory_changed: called when the working directory changes
 *
 * The virtual function table for the #CrshDirectoryHook interface.
 * Directory hooks are notified whenever the shell's current working
 * directory changes, enabling features like auto-env loading,
 * project detection, or directory-specific configuration.
 */
struct _CrshDirectoryHookInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_directory_changed) (CrshDirectoryHook *self,
                                  const gchar       *old_path,
                                  const gchar       *new_path);
};

/**
 * crsh_directory_hook_on_directory_changed:
 * @self: a #CrshDirectoryHook
 * @old_path: the previous working directory path
 * @new_path: the new working directory path
 *
 * Notifies the hook that the shell's working directory has changed
 * from @old_path to @new_path. Implementations can use this to
 * load per-directory configuration, activate virtual environments,
 * or update internal state.
 */
void crsh_directory_hook_on_directory_changed (CrshDirectoryHook *self,
                                               const gchar       *old_path,
                                               const gchar       *new_path);

G_END_DECLS

#endif /* CRSH_DIRECTORY_HOOK_H */

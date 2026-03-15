/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-startup-shutdown.h - CrshStartupShutdown GInterface */

#ifndef CRSH_STARTUP_SHUTDOWN_H
#define CRSH_STARTUP_SHUTDOWN_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_STARTUP_SHUTDOWN (crsh_startup_shutdown_get_type())

G_DECLARE_INTERFACE(CrshStartupShutdown, crsh_startup_shutdown, CRSH, STARTUP_SHUTDOWN, GObject)

/**
 * CrshStartupShutdownInterface:
 * @parent_iface: the parent interface
 * @on_startup: called when the shell starts up
 * @on_shutdown: called when the shell is shutting down
 *
 * The virtual function table for the #CrshStartupShutdown interface.
 * Modules implementing this interface are notified when the shell
 * starts up and shuts down, allowing them to initialize and clean
 * up resources, load and save state, or perform other lifecycle
 * management.
 */
struct _CrshStartupShutdownInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_startup)  (CrshStartupShutdown *self,
                         gpointer             shell);

    void (*on_shutdown) (CrshStartupShutdown *self,
                         gpointer             shell);
};

/**
 * crsh_startup_shutdown_on_startup:
 * @self: a #CrshStartupShutdown
 * @shell: the shell instance that is starting up
 *
 * Notifies the module that the shell has started. Implementations
 * should initialize any resources, load saved state, or register
 * additional hooks at this point.
 */
void crsh_startup_shutdown_on_startup (CrshStartupShutdown *self,
                                       gpointer             shell);

/**
 * crsh_startup_shutdown_on_shutdown:
 * @self: a #CrshStartupShutdown
 * @shell: the shell instance that is shutting down
 *
 * Notifies the module that the shell is about to exit. Implementations
 * should save state, flush buffers, release resources, and perform
 * any final cleanup.
 */
void crsh_startup_shutdown_on_shutdown (CrshStartupShutdown *self,
                                        gpointer             shell);

G_END_DECLS

#endif /* CRSH_STARTUP_SHUTDOWN_H */

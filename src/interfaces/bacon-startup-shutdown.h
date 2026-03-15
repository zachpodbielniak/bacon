/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-startup-shutdown.h - BaconStartupShutdown GInterface */

#ifndef BACON_STARTUP_SHUTDOWN_H
#define BACON_STARTUP_SHUTDOWN_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_STARTUP_SHUTDOWN (bacon_startup_shutdown_get_type())

G_DECLARE_INTERFACE(BaconStartupShutdown, bacon_startup_shutdown, BACON, STARTUP_SHUTDOWN, GObject)

/**
 * BaconStartupShutdownInterface:
 * @parent_iface: the parent interface
 * @on_startup: called when the shell starts up
 * @on_shutdown: called when the shell is shutting down
 *
 * The virtual function table for the #BaconStartupShutdown interface.
 * Modules implementing this interface are notified when the shell
 * starts up and shuts down, allowing them to initialize and clean
 * up resources, load and save state, or perform other lifecycle
 * management.
 */
struct _BaconStartupShutdownInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    void (*on_startup)  (BaconStartupShutdown *self,
                         gpointer             shell);

    void (*on_shutdown) (BaconStartupShutdown *self,
                         gpointer             shell);
};

/**
 * bacon_startup_shutdown_on_startup:
 * @self: a #BaconStartupShutdown
 * @shell: the shell instance that is starting up
 *
 * Notifies the module that the shell has started. Implementations
 * should initialize any resources, load saved state, or register
 * additional hooks at this point.
 */
void bacon_startup_shutdown_on_startup (BaconStartupShutdown *self,
                                       gpointer             shell);

/**
 * bacon_startup_shutdown_on_shutdown:
 * @self: a #BaconStartupShutdown
 * @shell: the shell instance that is shutting down
 *
 * Notifies the module that the shell is about to exit. Implementations
 * should save state, flush buffers, release resources, and perform
 * any final cleanup.
 */
void bacon_startup_shutdown_on_shutdown (BaconStartupShutdown *self,
                                        gpointer             shell);

G_END_DECLS

#endif /* BACON_STARTUP_SHUTDOWN_H */

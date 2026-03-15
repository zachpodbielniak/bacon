/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-startup-shutdown.c - BaconStartupShutdown GInterface implementation */

#define BACON_COMPILATION
#include "bacon-startup-shutdown.h"

/**
 * SECTION:bacon-startup-shutdown
 * @title: BaconStartupShutdown
 * @short_description: Interface for shell lifecycle notifications
 *
 * #BaconStartupShutdown is a GInterface for modules that need to
 * perform actions when the shell starts up or shuts down. Implementations
 * can load configuration, restore history, open database connections
 * during startup, and save state, flush caches, or release resources
 * during shutdown.
 *
 * All registered startup/shutdown hooks are called in registration
 * order during startup and reverse order during shutdown.
 */

G_DEFINE_INTERFACE(BaconStartupShutdown, bacon_startup_shutdown, G_TYPE_OBJECT)

static void
bacon_startup_shutdown_default_init(
    BaconStartupShutdownInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
bacon_startup_shutdown_on_startup(
    BaconStartupShutdown *self,
    gpointer             shell
){
    BaconStartupShutdownInterface *iface;

    g_return_if_fail(BACON_IS_STARTUP_SHUTDOWN(self));
    g_return_if_fail(shell != NULL);

    iface = BACON_STARTUP_SHUTDOWN_GET_IFACE(self);
    if (iface->on_startup != NULL)
        iface->on_startup(self, shell);
}

void
bacon_startup_shutdown_on_shutdown(
    BaconStartupShutdown *self,
    gpointer             shell
){
    BaconStartupShutdownInterface *iface;

    g_return_if_fail(BACON_IS_STARTUP_SHUTDOWN(self));
    g_return_if_fail(shell != NULL);

    iface = BACON_STARTUP_SHUTDOWN_GET_IFACE(self);
    if (iface->on_shutdown != NULL)
        iface->on_shutdown(self, shell);
}

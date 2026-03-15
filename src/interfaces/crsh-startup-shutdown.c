/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-startup-shutdown.c - CrshStartupShutdown GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-startup-shutdown.h"

/**
 * SECTION:crsh-startup-shutdown
 * @title: CrshStartupShutdown
 * @short_description: Interface for shell lifecycle notifications
 *
 * #CrshStartupShutdown is a GInterface for modules that need to
 * perform actions when the shell starts up or shuts down. Implementations
 * can load configuration, restore history, open database connections
 * during startup, and save state, flush caches, or release resources
 * during shutdown.
 *
 * All registered startup/shutdown hooks are called in registration
 * order during startup and reverse order during shutdown.
 */

G_DEFINE_INTERFACE(CrshStartupShutdown, crsh_startup_shutdown, G_TYPE_OBJECT)

static void
crsh_startup_shutdown_default_init(
    CrshStartupShutdownInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

void
crsh_startup_shutdown_on_startup(
    CrshStartupShutdown *self,
    gpointer             shell
){
    CrshStartupShutdownInterface *iface;

    g_return_if_fail(CRSH_IS_STARTUP_SHUTDOWN(self));
    g_return_if_fail(shell != NULL);

    iface = CRSH_STARTUP_SHUTDOWN_GET_IFACE(self);
    if (iface->on_startup != NULL)
        iface->on_startup(self, shell);
}

void
crsh_startup_shutdown_on_shutdown(
    CrshStartupShutdown *self,
    gpointer             shell
){
    CrshStartupShutdownInterface *iface;

    g_return_if_fail(CRSH_IS_STARTUP_SHUTDOWN(self));
    g_return_if_fail(shell != NULL);

    iface = CRSH_STARTUP_SHUTDOWN_GET_IFACE(self);
    if (iface->on_shutdown != NULL)
        iface->on_shutdown(self, shell);
}

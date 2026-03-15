/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command-interceptor.c - BaconCommandInterceptor GInterface implementation */

#define BACON_COMPILATION
#include "bacon-command-interceptor.h"

/**
 * SECTION:bacon-command-interceptor
 * @title: BaconCommandInterceptor
 * @short_description: Interface for intercepting commands before execution
 *
 * #BaconCommandInterceptor is a GInterface for modules that need to
 * inspect, modify, or fully handle parsed commands before the shell
 * executor runs them. This enables features like command logging,
 * access control, sudo integration, or custom dispatch logic.
 *
 * When a command is intercepted and fully handled, the interceptor
 * sets the exit code and returns %TRUE, preventing normal execution.
 */

G_DEFINE_INTERFACE(BaconCommandInterceptor, bacon_command_interceptor, G_TYPE_OBJECT)

static void
bacon_command_interceptor_default_init(
    BaconCommandInterceptorInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gboolean
bacon_command_interceptor_intercept_command(
    BaconCommandInterceptor *self,
    gpointer                pipeline,
    gint                   *exit_code
){
    BaconCommandInterceptorInterface *iface;

    g_return_val_if_fail(BACON_IS_COMMAND_INTERCEPTOR(self), FALSE);
    g_return_val_if_fail(pipeline != NULL, FALSE);
    g_return_val_if_fail(exit_code != NULL, FALSE);

    iface = BACON_COMMAND_INTERCEPTOR_GET_IFACE(self);
    g_return_val_if_fail(iface->intercept_command != NULL, FALSE);

    return iface->intercept_command(self, pipeline, exit_code);
}

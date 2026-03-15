/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-signal-handler.c - BaconSignalHandler GInterface implementation */

#define BACON_COMPILATION
#include "bacon-signal-handler.h"

/**
 * SECTION:bacon-signal-handler
 * @title: BaconSignalHandler
 * @short_description: Interface for handling Unix signals
 *
 * #BaconSignalHandler is a GInterface for modules that intercept and
 * handle Unix signals delivered to the shell process. Implementations
 * can handle SIGINT to cancel the current line, SIGWINCH to reflow
 * the prompt, SIGCHLD for job control, or any other signal.
 *
 * Multiple signal handlers can be registered; they are tried in order
 * until one returns %TRUE to indicate it handled the signal.
 */

G_DEFINE_INTERFACE(BaconSignalHandler, bacon_signal_handler, G_TYPE_OBJECT)

static void
bacon_signal_handler_default_init(
    BaconSignalHandlerInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gboolean
bacon_signal_handler_handle_signal(
    BaconSignalHandler *self,
    gint               signum
){
    BaconSignalHandlerInterface *iface;

    g_return_val_if_fail(BACON_IS_SIGNAL_HANDLER(self), FALSE);

    iface = BACON_SIGNAL_HANDLER_GET_IFACE(self);
    g_return_val_if_fail(iface->handle_signal != NULL, FALSE);

    return iface->handle_signal(self, signum);
}

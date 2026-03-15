/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-signal-handler.h - BaconSignalHandler GInterface */

#ifndef BACON_SIGNAL_HANDLER_H
#define BACON_SIGNAL_HANDLER_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_SIGNAL_HANDLER (bacon_signal_handler_get_type())

G_DECLARE_INTERFACE(BaconSignalHandler, bacon_signal_handler, BACON, SIGNAL_HANDLER, GObject)

/**
 * BaconSignalHandlerInterface:
 * @parent_iface: the parent interface
 * @handle_signal: attempts to handle a Unix signal
 *
 * The virtual function table for the #BaconSignalHandler interface.
 * Signal handlers allow modules to intercept Unix signals (SIGINT,
 * SIGTERM, SIGWINCH, etc.) and perform custom actions such as
 * cleaning up resources, resizing the terminal, or ignoring the
 * signal.
 */
struct _BaconSignalHandlerInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gboolean (*handle_signal) (BaconSignalHandler *self,
                               gint               signum);
};

/**
 * bacon_signal_handler_handle_signal:
 * @self: a #BaconSignalHandler
 * @signum: the Unix signal number (e.g., SIGINT, SIGTERM)
 *
 * Attempts to handle the given Unix signal. If the handler fully
 * processes the signal, it returns %TRUE and no further handlers
 * are called. If it returns %FALSE, the next handler in the chain
 * is tried.
 *
 * Note: Implementations must be async-signal-safe or defer work
 * to a safe context, since this may be called from a signal handler.
 *
 * Returns: %TRUE if the signal was handled, %FALSE to pass it along
 */
gboolean bacon_signal_handler_handle_signal (BaconSignalHandler *self,
                                            gint               signum);

G_END_DECLS

#endif /* BACON_SIGNAL_HANDLER_H */

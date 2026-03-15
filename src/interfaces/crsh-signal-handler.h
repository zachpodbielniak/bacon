/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-signal-handler.h - CrshSignalHandler GInterface */

#ifndef CRSH_SIGNAL_HANDLER_H
#define CRSH_SIGNAL_HANDLER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_SIGNAL_HANDLER (crsh_signal_handler_get_type())

G_DECLARE_INTERFACE(CrshSignalHandler, crsh_signal_handler, CRSH, SIGNAL_HANDLER, GObject)

/**
 * CrshSignalHandlerInterface:
 * @parent_iface: the parent interface
 * @handle_signal: attempts to handle a Unix signal
 *
 * The virtual function table for the #CrshSignalHandler interface.
 * Signal handlers allow modules to intercept Unix signals (SIGINT,
 * SIGTERM, SIGWINCH, etc.) and perform custom actions such as
 * cleaning up resources, resizing the terminal, or ignoring the
 * signal.
 */
struct _CrshSignalHandlerInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gboolean (*handle_signal) (CrshSignalHandler *self,
                               gint               signum);
};

/**
 * crsh_signal_handler_handle_signal:
 * @self: a #CrshSignalHandler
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
gboolean crsh_signal_handler_handle_signal (CrshSignalHandler *self,
                                            gint               signum);

G_END_DECLS

#endif /* CRSH_SIGNAL_HANDLER_H */

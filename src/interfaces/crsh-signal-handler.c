/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-signal-handler.c - CrshSignalHandler GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-signal-handler.h"

/**
 * SECTION:crsh-signal-handler
 * @title: CrshSignalHandler
 * @short_description: Interface for handling Unix signals
 *
 * #CrshSignalHandler is a GInterface for modules that intercept and
 * handle Unix signals delivered to the shell process. Implementations
 * can handle SIGINT to cancel the current line, SIGWINCH to reflow
 * the prompt, SIGCHLD for job control, or any other signal.
 *
 * Multiple signal handlers can be registered; they are tried in order
 * until one returns %TRUE to indicate it handled the signal.
 */

G_DEFINE_INTERFACE(CrshSignalHandler, crsh_signal_handler, G_TYPE_OBJECT)

static void
crsh_signal_handler_default_init(
    CrshSignalHandlerInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gboolean
crsh_signal_handler_handle_signal(
    CrshSignalHandler *self,
    gint               signum
){
    CrshSignalHandlerInterface *iface;

    g_return_val_if_fail(CRSH_IS_SIGNAL_HANDLER(self), FALSE);

    iface = CRSH_SIGNAL_HANDLER_GET_IFACE(self);
    g_return_val_if_fail(iface->handle_signal != NULL, FALSE);

    return iface->handle_signal(self, signum);
}

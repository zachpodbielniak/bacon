/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-error-handler.h - CrshErrorHandler GInterface */

#ifndef CRSH_ERROR_HANDLER_H
#define CRSH_ERROR_HANDLER_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_ERROR_HANDLER (crsh_error_handler_get_type())

G_DECLARE_INTERFACE(CrshErrorHandler, crsh_error_handler, CRSH, ERROR_HANDLER, GObject)

/**
 * CrshErrorHandlerInterface:
 * @parent_iface: the parent interface
 * @handle_error: attempts to handle a pipeline execution error
 *
 * The virtual function table for the #CrshErrorHandler interface.
 * Error handlers intercept pipeline execution errors and can provide
 * user-friendly messages, suggest corrections (e.g., "command not
 * found — did you mean ...?"), or suppress errors entirely.
 */
struct _CrshErrorHandlerInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gboolean (*handle_error) (CrshErrorHandler *self,
                              gpointer          pipeline,
                              const GError     *error,
                              gint              exit_code);
};

/**
 * crsh_error_handler_handle_error:
 * @self: a #CrshErrorHandler
 * @pipeline: the pipeline that produced the error
 * @error: the #GError describing the failure
 * @exit_code: the exit code from the failed command
 *
 * Attempts to handle a pipeline execution error. If the handler
 * fully handles the error (e.g., by printing a helpful message and
 * suppressing the default error output), it returns %TRUE. If it
 * returns %FALSE, the next error handler in the chain is tried,
 * and ultimately the shell's default error reporting is used.
 *
 * Returns: %TRUE if the error was handled, %FALSE to pass it along
 */
gboolean crsh_error_handler_handle_error (CrshErrorHandler *self,
                                          gpointer          pipeline,
                                          const GError     *error,
                                          gint              exit_code);

G_END_DECLS

#endif /* CRSH_ERROR_HANDLER_H */

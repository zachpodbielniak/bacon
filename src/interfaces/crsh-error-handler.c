/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-error-handler.c - CrshErrorHandler GInterface implementation */

#define CRSH_COMPILATION
#include "crsh-error-handler.h"

/**
 * SECTION:crsh-error-handler
 * @title: CrshErrorHandler
 * @short_description: Interface for handling pipeline execution errors
 *
 * #CrshErrorHandler is a GInterface for modules that intercept and
 * handle errors from pipeline execution. Implementations can provide
 * "did you mean?" suggestions for typos, format error messages for
 * readability, log errors, or implement error recovery strategies.
 *
 * Multiple error handlers can be registered; they are tried in order
 * until one returns %TRUE to indicate it handled the error.
 */

G_DEFINE_INTERFACE(CrshErrorHandler, crsh_error_handler, G_TYPE_OBJECT)

static void
crsh_error_handler_default_init(
    CrshErrorHandlerInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gboolean
crsh_error_handler_handle_error(
    CrshErrorHandler *self,
    gpointer          pipeline,
    const GError     *error,
    gint              exit_code
){
    CrshErrorHandlerInterface *iface;

    g_return_val_if_fail(CRSH_IS_ERROR_HANDLER(self), FALSE);
    g_return_val_if_fail(error != NULL, FALSE);

    iface = CRSH_ERROR_HANDLER_GET_IFACE(self);
    g_return_val_if_fail(iface->handle_error != NULL, FALSE);

    return iface->handle_error(self, pipeline, error, exit_code);
}

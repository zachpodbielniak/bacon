/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-error-handler.c - BaconErrorHandler GInterface implementation */

#define BACON_COMPILATION
#include "bacon-error-handler.h"

/**
 * SECTION:bacon-error-handler
 * @title: BaconErrorHandler
 * @short_description: Interface for handling pipeline execution errors
 *
 * #BaconErrorHandler is a GInterface for modules that intercept and
 * handle errors from pipeline execution. Implementations can provide
 * "did you mean?" suggestions for typos, format error messages for
 * readability, log errors, or implement error recovery strategies.
 *
 * Multiple error handlers can be registered; they are tried in order
 * until one returns %TRUE to indicate it handled the error.
 */

G_DEFINE_INTERFACE(BaconErrorHandler, bacon_error_handler, G_TYPE_OBJECT)

static void
bacon_error_handler_default_init(
    BaconErrorHandlerInterface *iface
){
    /* no default implementations or signals */
    (void)iface;
}

gboolean
bacon_error_handler_handle_error(
    BaconErrorHandler *self,
    gpointer          pipeline,
    const GError     *error,
    gint              exit_code
){
    BaconErrorHandlerInterface *iface;

    g_return_val_if_fail(BACON_IS_ERROR_HANDLER(self), FALSE);
    g_return_val_if_fail(error != NULL, FALSE);

    iface = BACON_ERROR_HANDLER_GET_IFACE(self);
    g_return_val_if_fail(iface->handle_error != NULL, FALSE);

    return iface->handle_error(self, pipeline, error, exit_code);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-command-interceptor.h - CrshCommandInterceptor GInterface */

#ifndef CRSH_COMMAND_INTERCEPTOR_H
#define CRSH_COMMAND_INTERCEPTOR_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_COMMAND_INTERCEPTOR (crsh_command_interceptor_get_type())

G_DECLARE_INTERFACE(CrshCommandInterceptor, crsh_command_interceptor, CRSH, COMMAND_INTERCEPTOR, GObject)

/**
 * CrshCommandInterceptorInterface:
 * @parent_iface: the parent interface
 * @intercept_command: inspects a parsed pipeline and optionally handles it
 *
 * The virtual function table for the #CrshCommandInterceptor interface.
 * Command interceptors sit between the parser and the executor, allowing
 * modules to inspect, modify, or fully handle a command before normal
 * execution proceeds.
 */
struct _CrshCommandInterceptorInterface
{
    GTypeInterface parent_iface;

    /* virtual methods */

    gboolean (*intercept_command) (CrshCommandInterceptor *self,
                                   gpointer                pipeline,
                                   gint                   *exit_code);
};

/**
 * crsh_command_interceptor_intercept_command:
 * @self: a #CrshCommandInterceptor
 * @pipeline: the parsed pipeline about to be executed
 * @exit_code: (out): return location for the exit code if the
 *             command was fully handled
 *
 * Inspects a parsed pipeline before execution. If the interceptor
 * fully handles the command, it sets @exit_code and returns %TRUE.
 * If it returns %FALSE, execution proceeds normally (possibly after
 * the interceptor has modified the pipeline in place).
 *
 * Returns: %TRUE if the command was fully handled and should not
 *          be executed, %FALSE to continue normal execution
 */
gboolean crsh_command_interceptor_intercept_command (CrshCommandInterceptor *self,
                                                     gpointer                pipeline,
                                                     gint                   *exit_code);

G_END_DECLS

#endif /* CRSH_COMMAND_INTERCEPTOR_H */

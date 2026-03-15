/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-redirection.h - I/O redirection boxed type */

#ifndef CRSH_REDIRECTION_H
#define CRSH_REDIRECTION_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include "../crsh-types.h"

G_BEGIN_DECLS

#define CRSH_TYPE_REDIRECTION (crsh_redirection_get_type())

GType crsh_redirection_get_type (void) G_GNUC_CONST;

/**
 * CrshRedirection:
 *
 * Describes a single I/O redirection for a command or pipeline stage.
 * Includes the mode (input, output, append, etc.), source file descriptor,
 * target filename or heredoc content, and whether clobbering is allowed.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _CrshRedirection
{
    CrshRedirectionMode mode;
    gint                source_fd;
    gchar              *target;
    gboolean            clobber;
};

/**
 * crsh_redirection_new:
 * @mode: the redirection mode
 * @source_fd: the source file descriptor (e.g. 0, 1, 2)
 * @target: the target filename or heredoc content
 * @clobber: whether to allow overwriting existing files
 *
 * Creates a new #CrshRedirection. The @target string is copied.
 *
 * Returns: (transfer full): a newly allocated #CrshRedirection.
 *     Free with crsh_redirection_free().
 */
CrshRedirection *crsh_redirection_new (CrshRedirectionMode  mode,
                                        gint                 source_fd,
                                        const gchar         *target,
                                        gboolean             clobber);

/**
 * crsh_redirection_copy:
 * @redir: a #CrshRedirection
 *
 * Creates a deep copy of @redir.
 *
 * Returns: (transfer full): a newly allocated copy of @redir.
 *     Free with crsh_redirection_free().
 */
CrshRedirection *crsh_redirection_copy (const CrshRedirection *redir);

/**
 * crsh_redirection_free:
 * @redir: (nullable): a #CrshRedirection, or %NULL
 *
 * Frees all resources associated with @redir. If @redir is %NULL,
 * this function does nothing.
 */
void crsh_redirection_free (CrshRedirection *redir);

/**
 * crsh_redirection_get_mode:
 * @redir: a #CrshRedirection
 *
 * Returns: the #CrshRedirectionMode of this redirection
 */
CrshRedirectionMode crsh_redirection_get_mode (const CrshRedirection *redir);

/**
 * crsh_redirection_get_source_fd:
 * @redir: a #CrshRedirection
 *
 * Returns: the source file descriptor
 */
gint crsh_redirection_get_source_fd (const CrshRedirection *redir);

/**
 * crsh_redirection_get_target:
 * @redir: a #CrshRedirection
 *
 * Returns: (transfer none): the target filename or heredoc content
 */
const gchar *crsh_redirection_get_target (const CrshRedirection *redir);

/**
 * crsh_redirection_get_clobber:
 * @redir: a #CrshRedirection
 *
 * Returns: %TRUE if clobbering (overwriting) is allowed
 */
gboolean crsh_redirection_get_clobber (const CrshRedirection *redir);

G_END_DECLS

#endif /* CRSH_REDIRECTION_H */

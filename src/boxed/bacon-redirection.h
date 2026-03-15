/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-redirection.h - I/O redirection boxed type */

#ifndef BACON_REDIRECTION_H
#define BACON_REDIRECTION_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_REDIRECTION (bacon_redirection_get_type())

GType bacon_redirection_get_type (void) G_GNUC_CONST;

/**
 * BaconRedirection:
 *
 * Describes a single I/O redirection for a command or pipeline stage.
 * Includes the mode (input, output, append, etc.), source file descriptor,
 * target filename or heredoc content, and whether clobbering is allowed.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconRedirection
{
    BaconRedirectionMode mode;
    gint                source_fd;
    gchar              *target;
    gboolean            clobber;
};

/**
 * bacon_redirection_new:
 * @mode: the redirection mode
 * @source_fd: the source file descriptor (e.g. 0, 1, 2)
 * @target: the target filename or heredoc content
 * @clobber: whether to allow overwriting existing files
 *
 * Creates a new #BaconRedirection. The @target string is copied.
 *
 * Returns: (transfer full): a newly allocated #BaconRedirection.
 *     Free with bacon_redirection_free().
 */
BaconRedirection *bacon_redirection_new (BaconRedirectionMode  mode,
                                        gint                 source_fd,
                                        const gchar         *target,
                                        gboolean             clobber);

/**
 * bacon_redirection_copy:
 * @redir: a #BaconRedirection
 *
 * Creates a deep copy of @redir.
 *
 * Returns: (transfer full): a newly allocated copy of @redir.
 *     Free with bacon_redirection_free().
 */
BaconRedirection *bacon_redirection_copy (const BaconRedirection *redir);

/**
 * bacon_redirection_free:
 * @redir: (nullable): a #BaconRedirection, or %NULL
 *
 * Frees all resources associated with @redir. If @redir is %NULL,
 * this function does nothing.
 */
void bacon_redirection_free (BaconRedirection *redir);

/**
 * bacon_redirection_get_mode:
 * @redir: a #BaconRedirection
 *
 * Returns: the #BaconRedirectionMode of this redirection
 */
BaconRedirectionMode bacon_redirection_get_mode (const BaconRedirection *redir);

/**
 * bacon_redirection_get_source_fd:
 * @redir: a #BaconRedirection
 *
 * Returns: the source file descriptor
 */
gint bacon_redirection_get_source_fd (const BaconRedirection *redir);

/**
 * bacon_redirection_get_target:
 * @redir: a #BaconRedirection
 *
 * Returns: (transfer none): the target filename or heredoc content
 */
const gchar *bacon_redirection_get_target (const BaconRedirection *redir);

/**
 * bacon_redirection_get_clobber:
 * @redir: a #BaconRedirection
 *
 * Returns: %TRUE if clobbering (overwriting) is allowed
 */
gboolean bacon_redirection_get_clobber (const BaconRedirection *redir);

G_END_DECLS

#endif /* BACON_REDIRECTION_H */

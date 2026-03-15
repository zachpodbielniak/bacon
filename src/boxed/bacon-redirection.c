/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-redirection.c - I/O redirection boxed type implementation */

#define BACON_COMPILATION
#include "bacon-redirection.h"

/**
 * SECTION:bacon-redirection
 * @title: BaconRedirection
 * @short_description: I/O redirection descriptor
 *
 * #BaconRedirection represents a single I/O redirection attached to
 * a command or pipeline stage. It specifies the redirection mode,
 * source file descriptor, target (filename or heredoc content),
 * and whether the noclobber option is overridden.
 */

G_DEFINE_BOXED_TYPE(BaconRedirection, bacon_redirection,
                    bacon_redirection_copy, bacon_redirection_free)

BaconRedirection *
bacon_redirection_new(BaconRedirectionMode  mode,
                     gint                 source_fd,
                     const gchar         *target,
                     gboolean             clobber)
{
    BaconRedirection *redir;

    redir = g_slice_new0(BaconRedirection);
    redir->mode      = mode;
    redir->source_fd = source_fd;
    redir->target    = g_strdup(target);
    redir->clobber   = clobber;

    return redir;
}

BaconRedirection *
bacon_redirection_copy(const BaconRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, NULL);

    return bacon_redirection_new(redir->mode,
                                redir->source_fd,
                                redir->target,
                                redir->clobber);
}

void
bacon_redirection_free(BaconRedirection *redir)
{
    if (redir == NULL)
        return;

    g_free(redir->target);
    g_slice_free(BaconRedirection, redir);
}

BaconRedirectionMode
bacon_redirection_get_mode(const BaconRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, BACON_REDIR_INPUT);

    return redir->mode;
}

gint
bacon_redirection_get_source_fd(const BaconRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, -1);

    return redir->source_fd;
}

const gchar *
bacon_redirection_get_target(const BaconRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, NULL);

    return redir->target;
}

gboolean
bacon_redirection_get_clobber(const BaconRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, FALSE);

    return redir->clobber;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-redirection.c - I/O redirection boxed type implementation */

#define CRSH_COMPILATION
#include "crsh-redirection.h"

/**
 * SECTION:crsh-redirection
 * @title: CrshRedirection
 * @short_description: I/O redirection descriptor
 *
 * #CrshRedirection represents a single I/O redirection attached to
 * a command or pipeline stage. It specifies the redirection mode,
 * source file descriptor, target (filename or heredoc content),
 * and whether the noclobber option is overridden.
 */

G_DEFINE_BOXED_TYPE(CrshRedirection, crsh_redirection,
                    crsh_redirection_copy, crsh_redirection_free)

CrshRedirection *
crsh_redirection_new(CrshRedirectionMode  mode,
                     gint                 source_fd,
                     const gchar         *target,
                     gboolean             clobber)
{
    CrshRedirection *redir;

    redir = g_slice_new0(CrshRedirection);
    redir->mode      = mode;
    redir->source_fd = source_fd;
    redir->target    = g_strdup(target);
    redir->clobber   = clobber;

    return redir;
}

CrshRedirection *
crsh_redirection_copy(const CrshRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, NULL);

    return crsh_redirection_new(redir->mode,
                                redir->source_fd,
                                redir->target,
                                redir->clobber);
}

void
crsh_redirection_free(CrshRedirection *redir)
{
    if (redir == NULL)
        return;

    g_free(redir->target);
    g_slice_free(CrshRedirection, redir);
}

CrshRedirectionMode
crsh_redirection_get_mode(const CrshRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, CRSH_REDIR_INPUT);

    return redir->mode;
}

gint
crsh_redirection_get_source_fd(const CrshRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, -1);

    return redir->source_fd;
}

const gchar *
crsh_redirection_get_target(const CrshRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, NULL);

    return redir->target;
}

gboolean
crsh_redirection_get_clobber(const CrshRedirection *redir)
{
    g_return_val_if_fail(redir != NULL, FALSE);

    return redir->clobber;
}

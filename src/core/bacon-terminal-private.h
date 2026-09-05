/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_TERMINAL_PRIVATE_H
#define BACON_TERMINAL_PRIVATE_H

#include <glib.h>
#include <signal.h>
#include <unistd.h>

/* A TTY alone does not authorize job control: library callers may share
 * their host's terminal, and background shell children inherit its fd.
 * Require foreground ownership and the SIGTTOU disposition installed by
 * interactive shell entry points. Do not change the host's signal policy.
 * Check before handoff; ownership necessarily changes during the job. */
static inline gboolean
bacon_terminal_can_handoff(void)
{
    struct sigaction action;

    return tcgetpgrp(STDIN_FILENO) == getpgrp()
        && sigaction(SIGTTOU, NULL, &action) == 0
        && action.sa_handler == SIG_IGN;
}

#endif /* BACON_TERMINAL_PRIVATE_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-trap-command.h - trap builtin command */

#ifndef BACON_TRAP_COMMAND_H
#define BACON_TRAP_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_TRAP_COMMAND (bacon_trap_command_get_type())

G_DECLARE_FINAL_TYPE(BaconTrapCommand, bacon_trap_command, BACON, TRAP_COMMAND, BaconCommand)

BaconTrapCommand *bacon_trap_command_new (void);

/**
 * bacon_trap_command_get_exit_action:
 *
 * Returns the action registered for the pseudo-signal EXIT
 * (`trap "..." EXIT`), or %NULL if none is set.
 *
 * EXIT is signal 0: there is no sigaction() for it, so the shell has to
 * run it explicitly on the way out.  Without this the action was stored
 * and printed by `trap -p` but never executed.
 *
 * Returns: (transfer none) (nullable): the EXIT trap action
 */
const gchar *bacon_trap_command_get_exit_action (void);

/**
 * bacon_trap_command_clear_exit_action:
 *
 * Forgets the EXIT trap.  The shell clears it before running it so a
 * trap that itself exits cannot recurse.
 */
void bacon_trap_command_clear_exit_action (void);

G_END_DECLS

#endif /* BACON_TRAP_COMMAND_H */

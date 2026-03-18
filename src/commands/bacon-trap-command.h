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

G_END_DECLS

#endif /* BACON_TRAP_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-kill-command.h - kill builtin command */

#ifndef BACON_KILL_COMMAND_H
#define BACON_KILL_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_KILL_COMMAND (bacon_kill_command_get_type())

G_DECLARE_FINAL_TYPE(BaconKillCommand, bacon_kill_command, BACON, KILL_COMMAND, BaconCommand)

BaconKillCommand *bacon_kill_command_new (void);

G_END_DECLS

#endif /* BACON_KILL_COMMAND_H */

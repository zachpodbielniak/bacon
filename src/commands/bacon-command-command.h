/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command-command.h - command builtin command */

#ifndef BACON_COMMAND_COMMAND_H
#define BACON_COMMAND_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_COMMAND_COMMAND (bacon_command_command_get_type())

G_DECLARE_FINAL_TYPE(BaconCommandCommand, bacon_command_command, BACON, COMMAND_COMMAND, BaconCommand)

BaconCommandCommand *bacon_command_command_new (void);

G_END_DECLS

#endif /* BACON_COMMAND_COMMAND_H */

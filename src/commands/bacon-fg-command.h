/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-fg-command.h - fg builtin command */

#ifndef BACON_FG_COMMAND_H
#define BACON_FG_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_FG_COMMAND (bacon_fg_command_get_type())

G_DECLARE_FINAL_TYPE(BaconFgCommand, bacon_fg_command, BACON, FG_COMMAND, BaconCommand)

BaconFgCommand *bacon_fg_command_new (void);

G_END_DECLS

#endif /* BACON_FG_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-shift-command.h - shift builtin command */

#ifndef BACON_SHIFT_COMMAND_H
#define BACON_SHIFT_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_SHIFT_COMMAND (bacon_shift_command_get_type())

G_DECLARE_FINAL_TYPE(BaconShiftCommand, bacon_shift_command, BACON, SHIFT_COMMAND, BaconCommand)

BaconShiftCommand *bacon_shift_command_new (void);

G_END_DECLS

#endif /* BACON_SHIFT_COMMAND_H */

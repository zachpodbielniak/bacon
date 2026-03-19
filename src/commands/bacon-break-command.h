/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-break-command.h - break builtin command */

#ifndef BACON_BREAK_COMMAND_H
#define BACON_BREAK_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_BREAK_COMMAND (bacon_break_command_get_type())

G_DECLARE_FINAL_TYPE(BaconBreakCommand, bacon_break_command, BACON, BREAK_COMMAND, BaconCommand)

BaconBreakCommand *bacon_break_command_new (void);

/* Flow control accessors */
gint bacon_break_get_level (void);
void bacon_break_decrement (void);
void bacon_break_clear     (void);

G_END_DECLS

#endif /* BACON_BREAK_COMMAND_H */

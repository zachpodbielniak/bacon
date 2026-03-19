/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-continue-command.h - continue builtin command */

#ifndef BACON_CONTINUE_COMMAND_H
#define BACON_CONTINUE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_CONTINUE_COMMAND (bacon_continue_command_get_type())

G_DECLARE_FINAL_TYPE(BaconContinueCommand, bacon_continue_command, BACON, CONTINUE_COMMAND, BaconCommand)

BaconContinueCommand *bacon_continue_command_new (void);

/* Flow control accessors */
gint bacon_continue_get_level (void);
void bacon_continue_decrement (void);
void bacon_continue_clear     (void);

G_END_DECLS

#endif /* BACON_CONTINUE_COMMAND_H */

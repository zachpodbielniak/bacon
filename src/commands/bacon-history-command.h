/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-history-command.h - history builtin command */

#ifndef BACON_HISTORY_COMMAND_H
#define BACON_HISTORY_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_HISTORY_COMMAND (bacon_history_command_get_type())

G_DECLARE_FINAL_TYPE(BaconHistoryCommand, bacon_history_command, BACON, HISTORY_COMMAND, BaconCommand)

BaconHistoryCommand *bacon_history_command_new (void);

G_END_DECLS

#endif /* BACON_HISTORY_COMMAND_H */

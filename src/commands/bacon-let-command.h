/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-let-command.h - let builtin command */

#ifndef BACON_LET_COMMAND_H
#define BACON_LET_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_LET_COMMAND (bacon_let_command_get_type())

G_DECLARE_FINAL_TYPE(BaconLetCommand, bacon_let_command, BACON, LET_COMMAND, BaconCommand)

BaconLetCommand *bacon_let_command_new (void);

G_END_DECLS

#endif /* BACON_LET_COMMAND_H */

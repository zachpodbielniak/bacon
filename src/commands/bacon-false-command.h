/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-false-command.h - false builtin command */

#ifndef BACON_FALSE_COMMAND_H
#define BACON_FALSE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_FALSE_COMMAND (bacon_false_command_get_type())

G_DECLARE_FINAL_TYPE(BaconFalseCommand, bacon_false_command, BACON, FALSE_COMMAND, BaconCommand)

BaconFalseCommand *bacon_false_command_new (void);

G_END_DECLS

#endif /* BACON_FALSE_COMMAND_H */

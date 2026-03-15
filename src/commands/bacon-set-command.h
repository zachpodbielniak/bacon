/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-set-command.h - set builtin command */

#ifndef BACON_SET_COMMAND_H
#define BACON_SET_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_SET_COMMAND (bacon_set_command_get_type())

G_DECLARE_FINAL_TYPE(BaconSetCommand, bacon_set_command, BACON, SET_COMMAND, BaconCommand)

BaconSetCommand *bacon_set_command_new (void);

G_END_DECLS

#endif /* BACON_SET_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-disown-command.h - disown builtin command */

#ifndef BACON_DISOWN_COMMAND_H
#define BACON_DISOWN_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_DISOWN_COMMAND (bacon_disown_command_get_type())

G_DECLARE_FINAL_TYPE(BaconDisownCommand, bacon_disown_command, BACON, DISOWN_COMMAND, BaconCommand)

BaconDisownCommand *bacon_disown_command_new (void);

G_END_DECLS

#endif /* BACON_DISOWN_COMMAND_H */

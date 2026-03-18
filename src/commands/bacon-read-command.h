/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-read-command.h - read builtin command */

#ifndef BACON_READ_COMMAND_H
#define BACON_READ_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_READ_COMMAND (bacon_read_command_get_type())

G_DECLARE_FINAL_TYPE(BaconReadCommand, bacon_read_command, BACON, READ_COMMAND, BaconCommand)

BaconReadCommand *bacon_read_command_new (void);

G_END_DECLS

#endif /* BACON_READ_COMMAND_H */

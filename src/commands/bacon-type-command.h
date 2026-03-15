/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-type-command.h - type builtin command */

#ifndef BACON_TYPE_COMMAND_H
#define BACON_TYPE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_TYPE_CMD (bacon_type_command_get_type())

G_DECLARE_FINAL_TYPE(BaconTypeCommand, bacon_type_command, BACON, TYPE_CMD, BaconCommand)

BaconTypeCommand *bacon_type_command_new (void);

G_END_DECLS

#endif /* BACON_TYPE_COMMAND_H */

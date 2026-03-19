/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-builtin-command.h - builtin builtin command */

#ifndef BACON_BUILTIN_COMMAND_H
#define BACON_BUILTIN_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_BUILTIN_COMMAND (bacon_builtin_command_get_type())

G_DECLARE_FINAL_TYPE(BaconBuiltinCommand, bacon_builtin_command, BACON, BUILTIN_COMMAND, BaconCommand)

BaconBuiltinCommand *bacon_builtin_command_new (void);

G_END_DECLS

#endif /* BACON_BUILTIN_COMMAND_H */

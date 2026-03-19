/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-readonly-command.h - readonly builtin command */

#ifndef BACON_READONLY_COMMAND_H
#define BACON_READONLY_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_READONLY_COMMAND (bacon_readonly_command_get_type())

G_DECLARE_FINAL_TYPE(BaconReadonlyCommand, bacon_readonly_command, BACON, READONLY_COMMAND, BaconCommand)

BaconReadonlyCommand *bacon_readonly_command_new (void);

G_END_DECLS

#endif /* BACON_READONLY_COMMAND_H */

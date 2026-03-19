/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bind-command.h - bind builtin command */

#ifndef BACON_BIND_COMMAND_H
#define BACON_BIND_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_BIND_COMMAND (bacon_bind_command_get_type())

G_DECLARE_FINAL_TYPE(BaconBindCommand, bacon_bind_command, BACON, BIND_COMMAND, BaconCommand)

BaconBindCommand *bacon_bind_command_new (void);

G_END_DECLS

#endif /* BACON_BIND_COMMAND_H */

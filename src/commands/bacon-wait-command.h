/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-wait-command.h - wait builtin command */

#ifndef BACON_WAIT_COMMAND_H
#define BACON_WAIT_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_WAIT_COMMAND (bacon_wait_command_get_type())

G_DECLARE_FINAL_TYPE(BaconWaitCommand, bacon_wait_command, BACON, WAIT_COMMAND, BaconCommand)

BaconWaitCommand *bacon_wait_command_new (void);

G_END_DECLS

#endif /* BACON_WAIT_COMMAND_H */

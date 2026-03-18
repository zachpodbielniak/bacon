/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-echo-command.h - echo builtin command */

#ifndef BACON_ECHO_COMMAND_H
#define BACON_ECHO_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_ECHO_COMMAND (bacon_echo_command_get_type())

G_DECLARE_FINAL_TYPE(BaconEchoCommand, bacon_echo_command, BACON, ECHO_COMMAND, BaconCommand)

BaconEchoCommand *bacon_echo_command_new (void);

G_END_DECLS

#endif /* BACON_ECHO_COMMAND_H */

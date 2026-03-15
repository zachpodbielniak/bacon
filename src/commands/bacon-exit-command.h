/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-exit-command.h - exit builtin command */

#ifndef BACON_EXIT_COMMAND_H
#define BACON_EXIT_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_EXIT_COMMAND (bacon_exit_command_get_type())

G_DECLARE_FINAL_TYPE(BaconExitCommand, bacon_exit_command, BACON, EXIT_COMMAND, BaconCommand)

BaconExitCommand *bacon_exit_command_new (void);

G_END_DECLS

#endif /* BACON_EXIT_COMMAND_H */

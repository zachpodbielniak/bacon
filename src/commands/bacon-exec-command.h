/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-exec-command.h - exec builtin command */

#ifndef BACON_EXEC_COMMAND_H
#define BACON_EXEC_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_EXEC_COMMAND (bacon_exec_command_get_type())

G_DECLARE_FINAL_TYPE(BaconExecCommand, bacon_exec_command, BACON, EXEC_COMMAND, BaconCommand)

BaconExecCommand *bacon_exec_command_new (void);

G_END_DECLS

#endif /* BACON_EXEC_COMMAND_H */

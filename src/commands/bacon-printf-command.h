/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-printf-command.h - printf builtin command */

#ifndef BACON_PRINTF_COMMAND_H
#define BACON_PRINTF_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_PRINTF_COMMAND (bacon_printf_command_get_type())

G_DECLARE_FINAL_TYPE(BaconPrintfCommand, bacon_printf_command, BACON, PRINTF_COMMAND, BaconCommand)

BaconPrintfCommand *bacon_printf_command_new (void);

G_END_DECLS

#endif /* BACON_PRINTF_COMMAND_H */

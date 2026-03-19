/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-help-command.h - help builtin command */

#ifndef BACON_HELP_COMMAND_H
#define BACON_HELP_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_HELP_COMMAND (bacon_help_command_get_type())

G_DECLARE_FINAL_TYPE(BaconHelpCommand, bacon_help_command, BACON, HELP_COMMAND, BaconCommand)

BaconHelpCommand *bacon_help_command_new (void);

G_END_DECLS

#endif /* BACON_HELP_COMMAND_H */

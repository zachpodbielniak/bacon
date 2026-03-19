/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bg-command.h - bg builtin command */

#ifndef BACON_BG_COMMAND_H
#define BACON_BG_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_BG_COMMAND (bacon_bg_command_get_type())

G_DECLARE_FINAL_TYPE(BaconBgCommand, bacon_bg_command, BACON, BG_COMMAND, BaconCommand)

BaconBgCommand *bacon_bg_command_new (void);

G_END_DECLS

#endif /* BACON_BG_COMMAND_H */

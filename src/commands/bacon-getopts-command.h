/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-getopts-command.h - getopts builtin command */

#ifndef BACON_GETOPTS_COMMAND_H
#define BACON_GETOPTS_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_GETOPTS_COMMAND (bacon_getopts_command_get_type())

G_DECLARE_FINAL_TYPE(BaconGetoptsCommand, bacon_getopts_command, BACON, GETOPTS_COMMAND, BaconCommand)

BaconGetoptsCommand *bacon_getopts_command_new (void);

G_END_DECLS

#endif /* BACON_GETOPTS_COMMAND_H */

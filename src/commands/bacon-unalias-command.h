/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-unalias-command.h - unalias builtin command */

#ifndef BACON_UNALIAS_COMMAND_H
#define BACON_UNALIAS_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_UNALIAS_COMMAND (bacon_unalias_command_get_type())

G_DECLARE_FINAL_TYPE(BaconUnaliasCommand, bacon_unalias_command, BACON, UNALIAS_COMMAND, BaconCommand)

BaconUnaliasCommand *bacon_unalias_command_new (void);

G_END_DECLS

#endif /* BACON_UNALIAS_COMMAND_H */

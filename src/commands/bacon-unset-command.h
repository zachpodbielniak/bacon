/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-unset-command.h - unset builtin command */

#ifndef BACON_UNSET_COMMAND_H
#define BACON_UNSET_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_UNSET_COMMAND (bacon_unset_command_get_type())

G_DECLARE_FINAL_TYPE(BaconUnsetCommand, bacon_unset_command, BACON, UNSET_COMMAND, BaconCommand)

BaconUnsetCommand *bacon_unset_command_new (void);

G_END_DECLS

#endif /* BACON_UNSET_COMMAND_H */

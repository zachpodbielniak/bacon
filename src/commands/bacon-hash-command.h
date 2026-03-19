/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-hash-command.h - hash builtin command */

#ifndef BACON_HASH_COMMAND_H
#define BACON_HASH_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_HASH_COMMAND (bacon_hash_command_get_type())

G_DECLARE_FINAL_TYPE(BaconHashCommand, bacon_hash_command, BACON, HASH_COMMAND, BaconCommand)

BaconHashCommand *bacon_hash_command_new (void);

G_END_DECLS

#endif /* BACON_HASH_COMMAND_H */

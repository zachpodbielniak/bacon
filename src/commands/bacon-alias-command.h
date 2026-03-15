/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-alias-command.h - alias builtin command */

#ifndef BACON_ALIAS_COMMAND_H
#define BACON_ALIAS_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_ALIAS_COMMAND (bacon_alias_command_get_type())

G_DECLARE_FINAL_TYPE(BaconAliasCommand, bacon_alias_command, BACON, ALIAS_COMMAND, BaconCommand)

BaconAliasCommand *bacon_alias_command_new (void);

G_END_DECLS

#endif /* BACON_ALIAS_COMMAND_H */

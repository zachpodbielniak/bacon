/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-local-command.h - local builtin command */

#ifndef BACON_LOCAL_COMMAND_H
#define BACON_LOCAL_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_LOCAL_COMMAND (bacon_local_command_get_type())

G_DECLARE_FINAL_TYPE(BaconLocalCommand, bacon_local_command, BACON, LOCAL_COMMAND, BaconCommand)

BaconLocalCommand *bacon_local_command_new (void);

G_END_DECLS

#endif /* BACON_LOCAL_COMMAND_H */

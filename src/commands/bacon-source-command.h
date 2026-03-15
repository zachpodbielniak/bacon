/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-source-command.h - source/. builtin command */

#ifndef BACON_SOURCE_COMMAND_H
#define BACON_SOURCE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_SOURCE_COMMAND (bacon_source_command_get_type())

G_DECLARE_FINAL_TYPE(BaconSourceCommand, bacon_source_command, BACON, SOURCE_COMMAND, BaconCommand)

BaconSourceCommand *bacon_source_command_new (void);

G_END_DECLS

#endif /* BACON_SOURCE_COMMAND_H */

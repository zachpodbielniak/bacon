/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pushd-command.h - pushd/popd/dirs builtin command */

#ifndef BACON_PUSHD_COMMAND_H
#define BACON_PUSHD_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_PUSHD_COMMAND (bacon_pushd_command_get_type())

G_DECLARE_FINAL_TYPE(BaconPushdCommand, bacon_pushd_command, BACON, PUSHD_COMMAND, BaconCommand)

BaconPushdCommand *bacon_pushd_command_new (void);

G_END_DECLS

#endif /* BACON_PUSHD_COMMAND_H */

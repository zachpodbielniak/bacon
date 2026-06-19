/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-mapfile-command.h - mapfile/readarray builtin command */

#ifndef BACON_MAPFILE_COMMAND_H
#define BACON_MAPFILE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_MAPFILE_COMMAND (bacon_mapfile_command_get_type())

G_DECLARE_FINAL_TYPE(BaconMapfileCommand, bacon_mapfile_command, BACON, MAPFILE_COMMAND, BaconCommand)

BaconMapfileCommand *bacon_mapfile_command_new (void);

G_END_DECLS

#endif /* BACON_MAPFILE_COMMAND_H */
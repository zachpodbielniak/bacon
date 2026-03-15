/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-export-command.h - export builtin command */

#ifndef BACON_EXPORT_COMMAND_H
#define BACON_EXPORT_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_EXPORT_COMMAND (bacon_export_command_get_type())

G_DECLARE_FINAL_TYPE(BaconExportCommand, bacon_export_command, BACON, EXPORT_COMMAND, BaconCommand)

BaconExportCommand *bacon_export_command_new (void);

G_END_DECLS

#endif /* BACON_EXPORT_COMMAND_H */

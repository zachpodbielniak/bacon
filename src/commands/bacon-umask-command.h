/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-umask-command.h - umask builtin command */

#ifndef BACON_UMASK_COMMAND_H
#define BACON_UMASK_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_UMASK_COMMAND (bacon_umask_command_get_type())

G_DECLARE_FINAL_TYPE(BaconUmaskCommand, bacon_umask_command, BACON, UMASK_COMMAND, BaconCommand)

BaconUmaskCommand *bacon_umask_command_new (void);

G_END_DECLS

#endif /* BACON_UMASK_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-true-command.h - true builtin command */

#ifndef BACON_TRUE_COMMAND_H
#define BACON_TRUE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_TRUE_COMMAND (bacon_true_command_get_type())

G_DECLARE_FINAL_TYPE(BaconTrueCommand, bacon_true_command, BACON, TRUE_COMMAND, BaconCommand)

BaconTrueCommand *bacon_true_command_new (void);

G_END_DECLS

#endif /* BACON_TRUE_COMMAND_H */

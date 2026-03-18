/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-eval-command.h - eval builtin command */

#ifndef BACON_EVAL_COMMAND_H
#define BACON_EVAL_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_EVAL_COMMAND (bacon_eval_command_get_type())

G_DECLARE_FINAL_TYPE(BaconEvalCommand, bacon_eval_command, BACON, EVAL_COMMAND, BaconCommand)

BaconEvalCommand *bacon_eval_command_new (void);

G_END_DECLS

#endif /* BACON_EVAL_COMMAND_H */

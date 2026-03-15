/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-history-command.h - history builtin command */

#ifndef CRSH_HISTORY_COMMAND_H
#define CRSH_HISTORY_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_HISTORY_COMMAND (crsh_history_command_get_type())

G_DECLARE_FINAL_TYPE(CrshHistoryCommand, crsh_history_command, CRSH, HISTORY_COMMAND, CrshCommand)

CrshHistoryCommand *crsh_history_command_new (void);

G_END_DECLS

#endif /* CRSH_HISTORY_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-set-command.h - set builtin command */

#ifndef CRSH_SET_COMMAND_H
#define CRSH_SET_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_SET_COMMAND (crsh_set_command_get_type())

G_DECLARE_FINAL_TYPE(CrshSetCommand, crsh_set_command, CRSH, SET_COMMAND, CrshCommand)

CrshSetCommand *crsh_set_command_new (void);

G_END_DECLS

#endif /* CRSH_SET_COMMAND_H */

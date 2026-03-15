/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-type-command.h - type builtin command */

#ifndef CRSH_TYPE_COMMAND_H
#define CRSH_TYPE_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_TYPE_CMD (crsh_type_command_get_type())

G_DECLARE_FINAL_TYPE(CrshTypeCommand, crsh_type_command, CRSH, TYPE_CMD, CrshCommand)

CrshTypeCommand *crsh_type_command_new (void);

G_END_DECLS

#endif /* CRSH_TYPE_COMMAND_H */

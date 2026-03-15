/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-alias-command.h - alias builtin command */

#ifndef CRSH_ALIAS_COMMAND_H
#define CRSH_ALIAS_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_ALIAS_COMMAND (crsh_alias_command_get_type())

G_DECLARE_FINAL_TYPE(CrshAliasCommand, crsh_alias_command, CRSH, ALIAS_COMMAND, CrshCommand)

CrshAliasCommand *crsh_alias_command_new (void);

G_END_DECLS

#endif /* CRSH_ALIAS_COMMAND_H */

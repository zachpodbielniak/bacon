/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-source-command.h - source/. builtin command */

#ifndef CRSH_SOURCE_COMMAND_H
#define CRSH_SOURCE_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_SOURCE_COMMAND (crsh_source_command_get_type())

G_DECLARE_FINAL_TYPE(CrshSourceCommand, crsh_source_command, CRSH, SOURCE_COMMAND, CrshCommand)

CrshSourceCommand *crsh_source_command_new (void);

G_END_DECLS

#endif /* CRSH_SOURCE_COMMAND_H */

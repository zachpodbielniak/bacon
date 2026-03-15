/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-exit-command.h - exit builtin command */

#ifndef CRSH_EXIT_COMMAND_H
#define CRSH_EXIT_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_EXIT_COMMAND (crsh_exit_command_get_type())

G_DECLARE_FINAL_TYPE(CrshExitCommand, crsh_exit_command, CRSH, EXIT_COMMAND, CrshCommand)

CrshExitCommand *crsh_exit_command_new (void);

G_END_DECLS

#endif /* CRSH_EXIT_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-export-command.h - export builtin command */

#ifndef CRSH_EXPORT_COMMAND_H
#define CRSH_EXPORT_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_EXPORT_COMMAND (crsh_export_command_get_type())

G_DECLARE_FINAL_TYPE(CrshExportCommand, crsh_export_command, CRSH, EXPORT_COMMAND, CrshCommand)

CrshExportCommand *crsh_export_command_new (void);

G_END_DECLS

#endif /* CRSH_EXPORT_COMMAND_H */

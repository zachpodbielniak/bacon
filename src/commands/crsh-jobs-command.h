/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-jobs-command.h - jobs builtin command */

#ifndef CRSH_JOBS_COMMAND_H
#define CRSH_JOBS_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include "crsh-command.h"

G_BEGIN_DECLS

#define CRSH_TYPE_JOBS_COMMAND (crsh_jobs_command_get_type())

G_DECLARE_FINAL_TYPE(CrshJobsCommand, crsh_jobs_command, CRSH, JOBS_COMMAND, CrshCommand)

CrshJobsCommand *crsh_jobs_command_new (void);

G_END_DECLS

#endif /* CRSH_JOBS_COMMAND_H */

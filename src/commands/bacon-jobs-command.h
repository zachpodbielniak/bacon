/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-jobs-command.h - jobs builtin command */

#ifndef BACON_JOBS_COMMAND_H
#define BACON_JOBS_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_JOBS_COMMAND (bacon_jobs_command_get_type())

G_DECLARE_FINAL_TYPE(BaconJobsCommand, bacon_jobs_command, BACON, JOBS_COMMAND, BaconCommand)

BaconJobsCommand *bacon_jobs_command_new (void);

G_END_DECLS

#endif /* BACON_JOBS_COMMAND_H */

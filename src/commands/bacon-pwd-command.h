/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pwd-command.h - pwd builtin command */

#ifndef BACON_PWD_COMMAND_H
#define BACON_PWD_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_PWD_COMMAND (bacon_pwd_command_get_type())

G_DECLARE_FINAL_TYPE(BaconPwdCommand, bacon_pwd_command, BACON, PWD_COMMAND, BaconCommand)

BaconPwdCommand *bacon_pwd_command_new (void);

G_END_DECLS

#endif /* BACON_PWD_COMMAND_H */

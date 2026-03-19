/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-return-command.h - return builtin command */

#ifndef BACON_RETURN_COMMAND_H
#define BACON_RETURN_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_RETURN_COMMAND (bacon_return_command_get_type())

G_DECLARE_FINAL_TYPE(BaconReturnCommand, bacon_return_command, BACON, RETURN_COMMAND, BaconCommand)

BaconReturnCommand *bacon_return_command_new (void);

/* Flow control accessors */
gboolean bacon_return_is_requested (void);
gint     bacon_return_get_value    (void);
void     bacon_return_clear        (void);

G_END_DECLS

#endif /* BACON_RETURN_COMMAND_H */

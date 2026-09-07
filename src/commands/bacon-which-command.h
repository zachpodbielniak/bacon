/* SPDX-License-Identifier: AGPL-3.0-or-later */

#ifndef BACON_WHICH_COMMAND_H
#define BACON_WHICH_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_WHICH_COMMAND (bacon_which_command_get_type())
G_DECLARE_FINAL_TYPE(BaconWhichCommand, bacon_which_command, BACON, WHICH_COMMAND, BaconCommand)

/**
 * bacon_which_command_new:
 *
 * Creates the command lookup builtin.
 *
 * Returns: (transfer full): a new #BaconWhichCommand
 */
BaconWhichCommand *
bacon_which_command_new(void);

G_END_DECLS

#endif /* BACON_WHICH_COMMAND_H */

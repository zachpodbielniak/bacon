/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-declare-command.h - declare/typeset builtin command */

#ifndef BACON_DECLARE_COMMAND_H
#define BACON_DECLARE_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_DECLARE_COMMAND (bacon_declare_command_get_type())

G_DECLARE_FINAL_TYPE(BaconDeclareCommand, bacon_declare_command, BACON, DECLARE_COMMAND, BaconCommand)

BaconDeclareCommand *bacon_declare_command_new (void);

/* Readonly / integer attribute helpers -- shared across builtins */
gboolean bacon_declare_is_readonly (const gchar *name);
void     bacon_declare_set_readonly (const gchar *name);
gboolean bacon_declare_is_integer  (const gchar *name);
void     bacon_declare_set_integer  (const gchar *name);

/* Both sets, for a copy of the shell in another process. */
G_GNUC_INTERNAL GVariant *bacon_declare_save_state (void);
G_GNUC_INTERNAL void      bacon_declare_restore_state (GVariant *state);

G_END_DECLS

#endif /* BACON_DECLARE_COMMAND_H */

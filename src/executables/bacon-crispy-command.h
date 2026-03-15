/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-crispy-command.h - Crispy C function executable wrapper */

#ifndef BACON_CRISPY_COMMAND_H
#define BACON_CRISPY_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_CRISPY_COMMAND (bacon_crispy_command_get_type())

G_DECLARE_FINAL_TYPE(BaconCrispyCommand, bacon_crispy_command, BACON, CRISPY_COMMAND, GObject)

/**
 * bacon_crispy_command_new:
 * @source_path: path to the crispy C source file
 *
 * Creates a new #BaconCrispyCommand that wraps a crispy C source
 * file.  The file will be compiled on first execution and the
 * compiled result cached.
 *
 * Returns: (transfer full): a new #BaconCrispyCommand
 */
BaconCrispyCommand *bacon_crispy_command_new (const gchar *source_path);

/**
 * bacon_crispy_command_get_source_path:
 * @self: a #BaconCrispyCommand
 *
 * Returns: (transfer none): the source file path
 */
const gchar *bacon_crispy_command_get_source_path (BaconCrispyCommand *self);

G_END_DECLS

#endif /* BACON_CRISPY_COMMAND_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-external-command.h - External binary executable wrapper */

#ifndef BACON_EXTERNAL_COMMAND_H
#define BACON_EXTERNAL_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_EXTERNAL_COMMAND (bacon_external_command_get_type())

G_DECLARE_FINAL_TYPE(BaconExternalCommand, bacon_external_command, BACON, EXTERNAL_COMMAND, GObject)

/**
 * bacon_external_command_new:
 * @path: the resolved full path to the external binary
 *
 * Creates a new #BaconExternalCommand wrapping the binary at @path.
 *
 * Returns: (transfer full): a new #BaconExternalCommand
 */
BaconExternalCommand *bacon_external_command_new (const gchar *path);

/**
 * bacon_external_command_get_path:
 * @self: a #BaconExternalCommand
 *
 * Returns: (transfer none): the full path to the binary
 */
const gchar *bacon_external_command_get_path (BaconExternalCommand *self);

G_END_DECLS

#endif /* BACON_EXTERNAL_COMMAND_H */

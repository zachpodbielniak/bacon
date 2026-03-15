/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-external-command.h - External binary executable wrapper */

#ifndef CRSH_EXTERNAL_COMMAND_H
#define CRSH_EXTERNAL_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_EXTERNAL_COMMAND (crsh_external_command_get_type())

G_DECLARE_FINAL_TYPE(CrshExternalCommand, crsh_external_command, CRSH, EXTERNAL_COMMAND, GObject)

/**
 * crsh_external_command_new:
 * @path: the resolved full path to the external binary
 *
 * Creates a new #CrshExternalCommand wrapping the binary at @path.
 *
 * Returns: (transfer full): a new #CrshExternalCommand
 */
CrshExternalCommand *crsh_external_command_new (const gchar *path);

/**
 * crsh_external_command_get_path:
 * @self: a #CrshExternalCommand
 *
 * Returns: (transfer none): the full path to the binary
 */
const gchar *crsh_external_command_get_path (CrshExternalCommand *self);

G_END_DECLS

#endif /* CRSH_EXTERNAL_COMMAND_H */

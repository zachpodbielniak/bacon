/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-crispy-command.h - Crispy C function executable wrapper */

#ifndef CRSH_CRISPY_COMMAND_H
#define CRSH_CRISPY_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_CRISPY_COMMAND (crsh_crispy_command_get_type())

G_DECLARE_FINAL_TYPE(CrshCrispyCommand, crsh_crispy_command, CRSH, CRISPY_COMMAND, GObject)

/**
 * crsh_crispy_command_new:
 * @source_path: path to the crispy C source file
 *
 * Creates a new #CrshCrispyCommand that wraps a crispy C source
 * file.  The file will be compiled on first execution and the
 * compiled result cached.
 *
 * Returns: (transfer full): a new #CrshCrispyCommand
 */
CrshCrispyCommand *crsh_crispy_command_new (const gchar *source_path);

/**
 * crsh_crispy_command_get_source_path:
 * @self: a #CrshCrispyCommand
 *
 * Returns: (transfer none): the source file path
 */
const gchar *crsh_crispy_command_get_source_path (CrshCrispyCommand *self);

G_END_DECLS

#endif /* CRSH_CRISPY_COMMAND_H */

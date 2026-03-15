/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-command.h - Abstract base class for shell builtins */

#ifndef CRSH_COMMAND_H
#define CRSH_COMMAND_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define CRSH_TYPE_COMMAND (crsh_command_get_type())

G_DECLARE_DERIVABLE_TYPE(CrshCommand, crsh_command, CRSH, COMMAND, GObject)

/**
 * CrshCommandClass:
 * @parent_class: the parent class
 * @run: execute the builtin with the given arguments and shell context
 * @get_name: return the canonical name of the builtin
 * @get_usage: return a usage string for the builtin
 * @get_help: return a help/description string
 * @padding: reserved for future virtual methods
 *
 * The virtual function table for #CrshCommand.  Concrete builtins
 * override run(), get_name(), get_usage(), and get_help().
 */
struct _CrshCommandClass
{
    GObjectClass parent_class;

    gint          (*run)       (CrshCommand  *self,
                                gint          argc,
                                gchar       **argv,
                                gpointer      shell,
                                GError      **error);

    const gchar * (*get_name)  (CrshCommand  *self);
    const gchar * (*get_usage) (CrshCommand  *self);
    const gchar * (*get_help)  (CrshCommand  *self);

    /*< private >*/
    gpointer padding[4];
};

/**
 * crsh_command_run:
 * @self: a #CrshCommand
 * @argc: number of arguments
 * @argv: (array length=argc): argument vector
 * @shell: the #CrshShell instance
 * @error: return location for a #GError, or %NULL
 *
 * Executes the builtin command.
 *
 * Returns: exit code (0 for success)
 */
gint crsh_command_run (CrshCommand  *self,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error);

/**
 * crsh_command_get_name:
 * @self: a #CrshCommand
 *
 * Returns: (transfer none): the builtin name
 */
const gchar *crsh_command_get_name (CrshCommand *self);

/**
 * crsh_command_get_usage:
 * @self: a #CrshCommand
 *
 * Returns: (transfer none): a usage string
 */
const gchar *crsh_command_get_usage (CrshCommand *self);

/**
 * crsh_command_get_help:
 * @self: a #CrshCommand
 *
 * Returns: (transfer none): a help string
 */
const gchar *crsh_command_get_help (CrshCommand *self);

G_END_DECLS

#endif /* CRSH_COMMAND_H */

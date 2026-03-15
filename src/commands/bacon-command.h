/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command.h - Abstract base class for shell builtins */

#ifndef BACON_COMMAND_H
#define BACON_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define BACON_TYPE_COMMAND (bacon_command_get_type())

G_DECLARE_DERIVABLE_TYPE(BaconCommand, bacon_command, BACON, COMMAND, GObject)

/**
 * BaconCommandClass:
 * @parent_class: the parent class
 * @run: execute the builtin with the given arguments and shell context
 * @get_name: return the canonical name of the builtin
 * @get_usage: return a usage string for the builtin
 * @get_help: return a help/description string
 * @padding: reserved for future virtual methods
 *
 * The virtual function table for #BaconCommand.  Concrete builtins
 * override run(), get_name(), get_usage(), and get_help().
 */
struct _BaconCommandClass
{
    GObjectClass parent_class;

    gint          (*run)       (BaconCommand  *self,
                                gint          argc,
                                gchar       **argv,
                                gpointer      shell,
                                GError      **error);

    const gchar * (*get_name)  (BaconCommand  *self);
    const gchar * (*get_usage) (BaconCommand  *self);
    const gchar * (*get_help)  (BaconCommand  *self);

    /*< private >*/
    gpointer padding[4];
};

/**
 * bacon_command_run:
 * @self: a #BaconCommand
 * @argc: number of arguments
 * @argv: (array length=argc): argument vector
 * @shell: the #BaconShell instance
 * @error: return location for a #GError, or %NULL
 *
 * Executes the builtin command.
 *
 * Returns: exit code (0 for success)
 */
gint bacon_command_run (BaconCommand  *self,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error);

/**
 * bacon_command_get_name:
 * @self: a #BaconCommand
 *
 * Returns: (transfer none): the builtin name
 */
const gchar *bacon_command_get_name (BaconCommand *self);

/**
 * bacon_command_get_usage:
 * @self: a #BaconCommand
 *
 * Returns: (transfer none): a usage string
 */
const gchar *bacon_command_get_usage (BaconCommand *self);

/**
 * bacon_command_get_help:
 * @self: a #BaconCommand
 *
 * Returns: (transfer none): a help string
 */
const gchar *bacon_command_get_help (BaconCommand *self);

G_END_DECLS

#endif /* BACON_COMMAND_H */

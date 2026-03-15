/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-alias-command.c - alias builtin: manage shell aliases */

#define BACON_COMPILATION
#include "bacon-alias-command.h"
#include "../bacon-types.h"

#include <string.h>

/**
 * SECTION:bacon-alias-command
 * @title: BaconAliasCommand
 * @short_description: The alias builtin
 *
 * Manages shell aliases.
 * - `alias name=value` defines an alias
 * - `alias name` shows the alias definition
 * - `alias` with no args lists all aliases
 *
 * Aliases are stored in a private hash table within this command
 * instance.  In a full shell the alias table would live on the
 * BaconShell, but this keeps the builtin self-contained.
 */

struct _BaconAliasCommand
{
    BaconCommand  parent_instance;
    GHashTable  *aliases;
};

G_DEFINE_FINAL_TYPE(BaconAliasCommand, bacon_alias_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_alias_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "alias";
}

static const gchar *
bacon_alias_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "alias [name[=value] ...]";
}

static const gchar *
bacon_alias_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Define or display shell aliases.";
}

static void
print_alias(gpointer key, gpointer value, gpointer user_data)
{
    (void)user_data;
    g_print("alias %s='%s'\n", (const gchar *)key, (const gchar *)value);
}

static gint
bacon_alias_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
    BaconAliasCommand *self;
    gint i;

    (void)shell;
    (void)error;

    self = BACON_ALIAS_COMMAND(cmd);

    if (argc < 2) {
        /* List all aliases */
        g_hash_table_foreach(self->aliases, print_alias, NULL);
        return 0;
    }

    for (i = 1; i < argc; i++) {
        gchar *eq;

        eq = strchr(argv[i], '=');
        if (eq != NULL) {
            /* name=value form */
            gchar *name;

            name = g_strndup(argv[i], (gsize)(eq - argv[i]));
            g_hash_table_replace(self->aliases,
                                 name,
                                 g_strdup(eq + 1));
        } else {
            /* Show alias definition */
            const gchar *val;

            val = g_hash_table_lookup(self->aliases, argv[i]);
            if (val != NULL) {
                g_print("alias %s='%s'\n", argv[i], val);
            } else {
                g_printerr("alias: %s: not found\n", argv[i]);
                return 1;
            }
        }
    }

    return 0;
}

static void
bacon_alias_command_finalize(GObject *object)
{
    BaconAliasCommand *self;

    self = BACON_ALIAS_COMMAND(object);
    g_hash_table_destroy(self->aliases);

    G_OBJECT_CLASS(bacon_alias_command_parent_class)->finalize(object);
}

static void
bacon_alias_command_class_init(BaconAliasCommandClass *klass)
{
    GObjectClass *object_class;
    BaconCommandClass *cmd_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = bacon_alias_command_finalize;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_alias_command_run;
    cmd_class->get_name  = bacon_alias_command_get_name;
    cmd_class->get_usage = bacon_alias_command_get_usage;
    cmd_class->get_help  = bacon_alias_command_get_help;
}

static void
bacon_alias_command_init(BaconAliasCommand *self)
{
    self->aliases = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_free);
}

BaconAliasCommand *
bacon_alias_command_new(void)
{
    return g_object_new(BACON_TYPE_ALIAS_COMMAND, NULL);
}

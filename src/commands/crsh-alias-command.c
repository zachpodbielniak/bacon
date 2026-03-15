/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-alias-command.c - alias builtin: manage shell aliases */

#define CRSH_COMPILATION
#include "crsh-alias-command.h"
#include "../crsh-types.h"

#include <string.h>

/**
 * SECTION:crsh-alias-command
 * @title: CrshAliasCommand
 * @short_description: The alias builtin
 *
 * Manages shell aliases.
 * - `alias name=value` defines an alias
 * - `alias name` shows the alias definition
 * - `alias` with no args lists all aliases
 *
 * Aliases are stored in a private hash table within this command
 * instance.  In a full shell the alias table would live on the
 * CrshShell, but this keeps the builtin self-contained.
 */

struct _CrshAliasCommand
{
    CrshCommand  parent_instance;
    GHashTable  *aliases;
};

G_DEFINE_FINAL_TYPE(CrshAliasCommand, crsh_alias_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_alias_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "alias";
}

static const gchar *
crsh_alias_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "alias [name[=value] ...]";
}

static const gchar *
crsh_alias_command_get_help(CrshCommand *cmd)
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
crsh_alias_command_run(CrshCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
    CrshAliasCommand *self;
    gint i;

    (void)shell;
    (void)error;

    self = CRSH_ALIAS_COMMAND(cmd);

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
crsh_alias_command_finalize(GObject *object)
{
    CrshAliasCommand *self;

    self = CRSH_ALIAS_COMMAND(object);
    g_hash_table_destroy(self->aliases);

    G_OBJECT_CLASS(crsh_alias_command_parent_class)->finalize(object);
}

static void
crsh_alias_command_class_init(CrshAliasCommandClass *klass)
{
    GObjectClass *object_class;
    CrshCommandClass *cmd_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = crsh_alias_command_finalize;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_alias_command_run;
    cmd_class->get_name  = crsh_alias_command_get_name;
    cmd_class->get_usage = crsh_alias_command_get_usage;
    cmd_class->get_help  = crsh_alias_command_get_help;
}

static void
crsh_alias_command_init(CrshAliasCommand *self)
{
    self->aliases = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_free);
}

CrshAliasCommand *
crsh_alias_command_new(void)
{
    return g_object_new(CRSH_TYPE_ALIAS_COMMAND, NULL);
}

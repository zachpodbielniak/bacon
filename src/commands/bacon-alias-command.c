/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-alias-command.c - alias builtin: manage shell aliases */

#define BACON_COMPILATION
#include "bacon-alias-command.h"
#include "../core/bacon-shell.h"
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
 * Aliases are stored on the BaconShell and shared with the
 * expansion engine so that defined aliases take effect immediately.
 */

struct _BaconAliasCommand
{
    BaconCommand  parent_instance;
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
    gint i;

    (void)cmd;
    (void)error;

    if (shell == NULL || !BACON_IS_SHELL(shell))
        return 1;

    if (argc < 2) {
        /* List all aliases */
        bacon_shell_foreach_alias(BACON_SHELL(shell), print_alias, NULL);
        return 0;
    }

    for (i = 1; i < argc; i++) {
        gchar *eq;

        eq = strchr(argv[i], '=');
        if (eq != NULL) {
            /* name=value form */
            gchar *name;

            name = g_strndup(argv[i], (gsize)(eq - argv[i]));
            bacon_shell_set_alias(BACON_SHELL(shell), name, eq + 1);
            g_free(name);
        } else {
            /* Show alias definition */
            const gchar *val;

            val = bacon_shell_get_alias(BACON_SHELL(shell), argv[i]);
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

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_alias_command_class_init(BaconAliasCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_alias_command_run;
    cmd_class->get_name  = bacon_alias_command_get_name;
    cmd_class->get_usage = bacon_alias_command_get_usage;
    cmd_class->get_help  = bacon_alias_command_get_help;
}

static void
bacon_alias_command_init(BaconAliasCommand *self)
{
    (void)self;
}

BaconAliasCommand *
bacon_alias_command_new(void)
{
    return g_object_new(BACON_TYPE_ALIAS_COMMAND, NULL);
}

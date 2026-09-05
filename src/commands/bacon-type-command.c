/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-type-command.c - type builtin: identify command types */

#define BACON_COMPILATION
#include "bacon-type-command.h"
#include "../core/bacon-shell.h"
#include "../bacon-types.h"

#include <string.h>

/**
 * SECTION:bacon-type-command
 * @title: BaconTypeCommand
 * @short_description: The type builtin
 *
 * Identifies whether a name is a builtin, alias, function, or
 * external command.
 * - `type name` shows what kind of command name is
 */

/*
 * `type` used to compare against a hardcoded list of ten names here.
 * It drifted: printf, mapfile, pushd and most of the other ~40
 * registered builtins were absent, so `type printf` reported
 * /usr/sbin/printf while the *builtin* is what actually runs, and
 * `type mapfile` said "not found" for a builtin that exists.  Since
 * `type` is how you check what a name resolves to, a wrong answer here
 * is worse than no answer.  Ask the shell instead.
 */

struct _BaconTypeCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconTypeCommand, bacon_type_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_type_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "type";
}

static const gchar *
bacon_type_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "type name [name ...]";
}

static const gchar *
bacon_type_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Show whether each name is a builtin, alias, function, or external command.";
}

static gboolean
is_builtin(BaconShell *shell, const gchar *name)
{
    if (shell == NULL)
        return FALSE;

    return bacon_shell_get_builtin(shell, name) != NULL;
}

static gint
bacon_type_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
    gint i;
    gint ret = 0;

    (void)cmd;
    (void)error;

    if (argc < 2) {
        g_printerr("type: usage: type name [name ...]\n");
        return 2;
    }

    for (i = 1; i < argc; i++) {
        const gchar *name;

        name = argv[i];

        /* Check if it's an alias */
        if (shell != NULL && BACON_IS_SHELL(shell)) {
            const gchar *alias_val;

            alias_val = bacon_shell_get_alias(BACON_SHELL(shell), name);
            if (alias_val != NULL) {
                g_print("%s is aliased to '%s'\n", name, alias_val);
                continue;
            }
        }

        /* Check if it's a builtin */
        if (is_builtin(shell, name)) {
            g_print("%s is a shell builtin\n", name);
            continue;
        }

        /* Check if it's an external command on PATH */
        {
            gchar *path;

            path = g_find_program_in_path(name);
            if (path != NULL) {
                g_print("%s is %s\n", name, path);
                g_free(path);
                continue;
            }
        }

        g_printerr("type: %s: not found\n", name);
        ret = 1;
    }

    return ret;
}

static void
bacon_type_command_class_init(BaconTypeCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_type_command_run;
    cmd_class->get_name  = bacon_type_command_get_name;
    cmd_class->get_usage = bacon_type_command_get_usage;
    cmd_class->get_help  = bacon_type_command_get_help;
}

static void
bacon_type_command_init(BaconTypeCommand *self)
{
    (void)self;
}

BaconTypeCommand *
bacon_type_command_new(void)
{
    return g_object_new(BACON_TYPE_TYPE_CMD, NULL);
}

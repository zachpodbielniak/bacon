/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-type-command.c - type builtin: identify command types */

#define CRSH_COMPILATION
#include "crsh-type-command.h"
#include "../crsh-types.h"

#include <string.h>

/**
 * SECTION:crsh-type-command
 * @title: CrshTypeCommand
 * @short_description: The type builtin
 *
 * Identifies whether a name is a builtin, alias, function, or
 * external command.
 * - `type name` shows what kind of command name is
 */

/* List of known builtins for identification */
static const gchar * const builtin_names[] = {
    "cd", "export", "alias", "source", ".", "history",
    "jobs", "type", "set", "exit", NULL
};

struct _CrshTypeCommand
{
    CrshCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(CrshTypeCommand, crsh_type_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_type_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "type";
}

static const gchar *
crsh_type_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "type name [name ...]";
}

static const gchar *
crsh_type_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "Show whether each name is a builtin, alias, function, or external command.";
}

static gboolean
is_builtin(const gchar *name)
{
    const gchar * const *p;

    for (p = builtin_names; *p != NULL; p++) {
        if (g_strcmp0(*p, name) == 0)
            return TRUE;
    }
    return FALSE;
}

static gint
crsh_type_command_run(CrshCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
    gint i;
    gint ret = 0;

    (void)cmd;
    (void)shell;
    (void)error;

    if (argc < 2) {
        g_printerr("type: usage: type name [name ...]\n");
        return 2;
    }

    for (i = 1; i < argc; i++) {
        const gchar *name;

        name = argv[i];

        /* Check if it's a builtin */
        if (is_builtin(name)) {
            g_print("%s is a shell builtin\n", name);
            continue;
        }

        /*
         * TODO: Check aliases (from shell alias table)
         * TODO: Check functions (from shell function table)
         */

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
crsh_type_command_class_init(CrshTypeCommandClass *klass)
{
    CrshCommandClass *cmd_class;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_type_command_run;
    cmd_class->get_name  = crsh_type_command_get_name;
    cmd_class->get_usage = crsh_type_command_get_usage;
    cmd_class->get_help  = crsh_type_command_get_help;
}

static void
crsh_type_command_init(CrshTypeCommand *self)
{
    (void)self;
}

CrshTypeCommand *
crsh_type_command_new(void)
{
    return g_object_new(CRSH_TYPE_TYPE_CMD, NULL);
}

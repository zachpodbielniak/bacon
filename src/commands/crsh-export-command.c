/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-export-command.c - export builtin: set environment variables */

#define CRSH_COMPILATION
#include "crsh-export-command.h"
#include "../core/crsh-shell.h"
#include "../core/crsh-environment.h"
#include "../crsh-types.h"

#include <string.h>
#include <stdlib.h>

/**
 * SECTION:crsh-export-command
 * @title: CrshExportCommand
 * @short_description: The export builtin
 *
 * Sets or marks environment variables for export.
 * - `export NAME=value` sets and exports
 * - `export NAME` marks an existing variable for export
 * - `export` with no args lists exported variables
 */

struct _CrshExportCommand
{
    CrshCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(CrshExportCommand, crsh_export_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_export_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "export";
}

static const gchar *
crsh_export_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "export [NAME[=value] ...]";
}

static const gchar *
crsh_export_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "Set or mark environment variables for export to child processes.";
}

static gint
crsh_export_command_run(CrshCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
    CrshShell *shell;
    CrshEnvironment *env;
    gint i;

    (void)cmd;
    (void)error;

    shell = (shell_ptr != NULL) ? CRSH_SHELL(shell_ptr) : NULL;
    env = (shell != NULL) ? crsh_shell_get_environment(shell) : NULL;

    if (argc < 2) {
        /* List all exported variables */
        if (env != NULL) {
            gchar **strv;
            gchar **p;

            strv = crsh_environment_get_environ(env);
            for (p = strv; p != NULL && *p != NULL; p++) {
                g_print("declare -x %s\n", *p);
            }
            g_strfreev(strv);
        } else {
            gchar **envp;
            gchar **p;

            envp = g_get_environ();
            for (p = envp; *p != NULL; p++) {
                g_print("declare -x %s\n", *p);
            }
            g_strfreev(envp);
        }
        return 0;
    }

    for (i = 1; i < argc; i++) {
        gchar *eq;

        eq = strchr(argv[i], '=');
        if (eq != NULL) {
            /* NAME=value form */
            gchar *name;
            const gchar *value;

            name = g_strndup(argv[i], (gsize)(eq - argv[i]));
            value = eq + 1;

            if (env != NULL) {
                crsh_environment_set(env, name, value);
                crsh_environment_export(env, name);
            }
            /* Also set in the process environment for child processes */
            g_setenv(name, value, TRUE);
            g_free(name);
        } else {
            /* Just "export NAME" — mark for export */
            if (env != NULL) {
                crsh_environment_export(env, argv[i]);
                /* Also sync to process env if it exists */
                {
                    const gchar *val;

                    val = crsh_environment_get(env, argv[i]);
                    if (val != NULL)
                        g_setenv(argv[i], val, TRUE);
                }
            }
        }
    }

    return 0;
}

static void
crsh_export_command_class_init(CrshExportCommandClass *klass)
{
    CrshCommandClass *cmd_class;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_export_command_run;
    cmd_class->get_name  = crsh_export_command_get_name;
    cmd_class->get_usage = crsh_export_command_get_usage;
    cmd_class->get_help  = crsh_export_command_get_help;
}

static void
crsh_export_command_init(CrshExportCommand *self)
{
    (void)self;
}

CrshExportCommand *
crsh_export_command_new(void)
{
    return g_object_new(CRSH_TYPE_EXPORT_COMMAND, NULL);
}

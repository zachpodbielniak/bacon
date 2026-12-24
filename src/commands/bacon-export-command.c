/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-export-command.c - export builtin: set environment variables */

#define BACON_COMPILATION
#include "bacon-export-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>

/**
 * SECTION:bacon-export-command
 * @title: BaconExportCommand
 * @short_description: The export builtin
 *
 * Sets or marks environment variables for export.
 * - `export NAME=value` sets and exports
 * - `export NAME` marks an existing variable for export
 * - `export` with no args lists exported variables
 */

struct _BaconExportCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconExportCommand, bacon_export_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_export_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "export";
}

static const gchar *
bacon_export_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "export [NAME[=value] ...]";
}

static const gchar *
bacon_export_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Set or mark environment variables for export to child processes.";
}

static gint
bacon_export_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
    BaconShell *shell;
    BaconEnvironment *env;
    gint i;

    (void)cmd;
    (void)error;

    shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
    env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

    if (argc < 2 || (argc == 2 && g_strcmp0(argv[1], "-p") == 0)) {
        /* List all exported variables */
        if (env != NULL) {
            gchar **strv;
            gchar **p;

            strv = bacon_environment_get_environ(env);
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
                bacon_environment_set(env, name, value);
                bacon_environment_export(env, name);
            }
            /* Also set in the process environment for child processes */
            g_setenv(name, value, TRUE);
            g_free(name);
        } else {
            /* Just "export NAME" — mark for export */
            if (env != NULL) {
                bacon_environment_export(env, argv[i]);
                /* Also sync to process env if it exists */
                {
                    const gchar *val;

                    val = bacon_environment_get(env, argv[i]);
                    if (val != NULL)
                        g_setenv(argv[i], val, TRUE);
                }
            }
        }
    }

    return 0;
}

static void
bacon_export_command_class_init(BaconExportCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_export_command_run;
    cmd_class->get_name  = bacon_export_command_get_name;
    cmd_class->get_usage = bacon_export_command_get_usage;
    cmd_class->get_help  = bacon_export_command_get_help;
}

static void
bacon_export_command_init(BaconExportCommand *self)
{
    (void)self;
}

BaconExportCommand *
bacon_export_command_new(void)
{
    return g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL);
}

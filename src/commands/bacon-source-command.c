/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-source-command.c - source/. builtin: source a script file */

#define BACON_COMPILATION
#include "bacon-source-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <string.h>

/**
 * SECTION:bacon-source-command
 * @title: BaconSourceCommand
 * @short_description: The source (.) builtin
 *
 * Sources a shell script or crispy C file in the current shell
 * context.
 * - `source file` or `. file`
 *
 * The file is read and each line is executed.  Crispy C files
 * (ending in .c) would be compiled and executed via the crispy
 * subsystem.  For now, plain text scripts are read line by line.
 */

struct _BaconSourceCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconSourceCommand, bacon_source_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_source_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "source";
}

static const gchar *
bacon_source_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "source file [args]";
}

static const gchar *
bacon_source_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Execute commands from a file in the current shell environment.";
}

static gint
bacon_source_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
    BaconShell *shell;
    const gchar *filename;
    GError *local_error = NULL;

    (void)cmd;

    if (argc < 2) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                    "source: filename argument required");
        return 2;
    }

    shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
    if (shell == NULL) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                    "source: no shell context");
        return 2;
    }

    filename = argv[1];

    if (!bacon_shell_source_file(shell, filename, &local_error)) {
        g_printerr("source: %s: %s\n", filename, local_error->message);
        g_error_free(local_error);
        return 1;
    }

    return 0;
}

static void
bacon_source_command_class_init(BaconSourceCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_source_command_run;
    cmd_class->get_name  = bacon_source_command_get_name;
    cmd_class->get_usage = bacon_source_command_get_usage;
    cmd_class->get_help  = bacon_source_command_get_help;
}

static void
bacon_source_command_init(BaconSourceCommand *self)
{
    (void)self;
}

BaconSourceCommand *
bacon_source_command_new(void)
{
    return g_object_new(BACON_TYPE_SOURCE_COMMAND, NULL);
}

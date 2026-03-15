/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-exit-command.c - exit builtin: exit the shell */

#define BACON_COMPILATION
#include "bacon-exit-command.h"
#include "../bacon-types.h"

#include <stdlib.h>
#include <string.h>

/**
 * SECTION:bacon-exit-command
 * @title: BaconExitCommand
 * @short_description: The exit builtin
 *
 * Exits the shell with an optional exit code.
 * - `exit` exits with the last command's exit code (default 0)
 * - `exit N` exits with code N
 */

struct _BaconExitCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconExitCommand, bacon_exit_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_exit_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "exit";
}

static const gchar *
bacon_exit_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "exit [n]";
}

static const gchar *
bacon_exit_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Exit the shell with optional exit status n.";
}

static gint
bacon_exit_command_run(BaconCommand  *cmd,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
    gint code = 0;

    (void)cmd;
    (void)shell;

    if (argc >= 2) {
        gchar *endptr;
        glong val;

        val = strtol(argv[1], &endptr, 10);
        if (*endptr != '\0') {
            g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                        "exit: %s: numeric argument required", argv[1]);
            return 2;
        }
        code = (gint)(val & 0xFF);
    }

    /*
     * In a fully connected shell, this would signal the shell's
     * main loop to exit rather than calling exit() directly.
     * For now, we just return the exit code; the shell REPL
     * should check for the "exit" builtin and break its loop.
     *
     * We return the code + a sentinel offset to distinguish
     * "exit was called" from "command returned N".  The shell
     * main loop can check for this.  A cleaner approach would
     * be a GError with a specific code, but this works for now.
     */

    /*
     * Actually, let's set a special environment variable that the
     * shell loop can check, and return the requested code.
     */
    g_setenv("BACON_EXIT_REQUESTED", "1", TRUE);

    return code;
}

static void
bacon_exit_command_class_init(BaconExitCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_exit_command_run;
    cmd_class->get_name  = bacon_exit_command_get_name;
    cmd_class->get_usage = bacon_exit_command_get_usage;
    cmd_class->get_help  = bacon_exit_command_get_help;
}

static void
bacon_exit_command_init(BaconExitCommand *self)
{
    (void)self;
}

BaconExitCommand *
bacon_exit_command_new(void)
{
    return g_object_new(BACON_TYPE_EXIT_COMMAND, NULL);
}

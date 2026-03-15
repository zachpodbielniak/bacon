/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-source-command.c - source/. builtin: source a script file */

#define BACON_COMPILATION
#include "bacon-source-command.h"
#include "../bacon-types.h"

#include <string.h>
#include <sys/wait.h>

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
                        gpointer      shell,
                        GError      **error)
{
    const gchar *filename;
    gchar *contents;
    gsize length;
    GError *local_error = NULL;

    (void)cmd;
    (void)shell;

    if (argc < 2) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                    "source: filename argument required");
        return 2;
    }

    filename = argv[1];

    if (!g_file_get_contents(filename, &contents, &length, &local_error)) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_NOT_FOUND,
                    "source: %s: %s", filename, local_error->message);
        g_error_free(local_error);
        return 1;
    }

    /*
     * In a fully connected shell, each line of the file would be
     * passed to the shell's parser and executor.  For now, we
     * execute the file content via /bin/sh as a reasonable default.
     * When BaconShell gains an eval method, this should use it.
     */
    if (g_str_has_suffix(filename, ".c")) {
        /*
         * Crispy C file - would be compiled and executed via
         * the crispy subsystem.  For now, just print a note.
         */
        g_printerr("source: crispy C sourcing not yet implemented: %s\n",
                    filename);
        g_free(contents);
        return 1;
    } else {
        /* Shell script - execute line by line via system() */
        gchar **lines;
        gchar **p;
        gint ret = 0;

        lines = g_strsplit(contents, "\n", -1);
        for (p = lines; *p != NULL; p++) {
            gchar *line;

            line = g_strstrip(*p);
            if (line[0] == '\0' || line[0] == '#')
                continue;

            /*
             * In a real implementation this would call
             * bacon_shell_eval_line(shell, line, error).
             * For now we use g_spawn to run each line.
             */
            {
                gchar *sh_argv[4];
                gint exit_status = 0;

                sh_argv[0] = (gchar *)"/bin/sh";
                sh_argv[1] = (gchar *)"-c";
                sh_argv[2] = line;
                sh_argv[3] = NULL;

                if (!g_spawn_sync(NULL, sh_argv, NULL,
                                  G_SPAWN_SEARCH_PATH,
                                  NULL, NULL,
                                  NULL, NULL,
                                  &exit_status, &local_error)) {
                    g_printerr("source: %s: %s\n", line,
                               local_error->message);
                    g_clear_error(&local_error);
                    ret = 1;
                    break;
                }

                if (WIFEXITED(exit_status) &&
                    WEXITSTATUS(exit_status) != 0) {
                    ret = WEXITSTATUS(exit_status);
                }
            }
        }

        g_strfreev(lines);
        g_free(contents);
        return ret;
    }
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

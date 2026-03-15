/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-history-command.c - history builtin: manage command history */

#define CRSH_COMPILATION
#include "crsh-history-command.h"
#include "../crsh-types.h"

#include <string.h>

/**
 * SECTION:crsh-history-command
 * @title: CrshHistoryCommand
 * @short_description: The history builtin
 *
 * Manages command history.
 * - `history` lists all history entries
 * - `history -c` clears history
 * - `history -w` writes history to file
 * - `history -r` reads history from file
 *
 * This implementation maintains its own in-memory history list.
 * In a full shell, it would delegate to CrshHistory.
 */

struct _CrshHistoryCommand
{
    CrshCommand  parent_instance;
    GPtrArray   *entries;
    gchar       *history_file;
};

G_DEFINE_FINAL_TYPE(CrshHistoryCommand, crsh_history_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_history_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "history";
}

static const gchar *
crsh_history_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "history [-c | -w | -r]";
}

static const gchar *
crsh_history_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "Display or manipulate command history.";
}

static gchar *
get_default_history_file(void)
{
    const gchar *home;

    home = g_getenv("HOME");
    if (home == NULL)
        home = g_get_home_dir();

    return g_build_filename(home, ".crsh_history", NULL);
}

static gint
crsh_history_command_run(CrshCommand  *cmd,
                         gint          argc,
                         gchar       **argv,
                         gpointer      shell,
                         GError      **error)
{
    CrshHistoryCommand *self;

    (void)shell;

    self = CRSH_HISTORY_COMMAND(cmd);

    if (argc < 2) {
        /* List all history entries */
        guint i;

        for (i = 0; i < self->entries->len; i++) {
            g_print("%5u  %s\n", i + 1,
                    (const gchar *)g_ptr_array_index(self->entries, i));
        }
        return 0;
    }

    if (g_strcmp0(argv[1], "-c") == 0) {
        /* Clear history */
        g_ptr_array_set_size(self->entries, 0);
        return 0;
    }

    if (g_strcmp0(argv[1], "-w") == 0) {
        /* Write history to file */
        GString *buf;
        gchar *path;
        GError *local_error = NULL;
        guint i;

        buf = g_string_new(NULL);
        for (i = 0; i < self->entries->len; i++) {
            g_string_append(buf,
                            (const gchar *)g_ptr_array_index(self->entries, i));
            g_string_append_c(buf, '\n');
        }

        path = self->history_file ? g_strdup(self->history_file)
                                  : get_default_history_file();

        if (!g_file_set_contents(path, buf->str, (gssize)buf->len,
                                 &local_error)) {
            g_set_error(error, CRSH_ERROR, CRSH_ERROR_IO,
                        "history: write failed: %s", local_error->message);
            g_error_free(local_error);
            g_string_free(buf, TRUE);
            g_free(path);
            return 1;
        }

        g_string_free(buf, TRUE);
        g_free(path);
        return 0;
    }

    if (g_strcmp0(argv[1], "-r") == 0) {
        /* Read history from file */
        gchar *path;
        gchar *contents;
        gchar **lines;
        gchar **p;
        GError *local_error = NULL;

        path = self->history_file ? g_strdup(self->history_file)
                                  : get_default_history_file();

        if (!g_file_get_contents(path, &contents, NULL, &local_error)) {
            g_set_error(error, CRSH_ERROR, CRSH_ERROR_IO,
                        "history: read failed: %s", local_error->message);
            g_error_free(local_error);
            g_free(path);
            return 1;
        }

        lines = g_strsplit(contents, "\n", -1);
        for (p = lines; *p != NULL; p++) {
            if ((*p)[0] != '\0') {
                g_ptr_array_add(self->entries, g_strdup(*p));
            }
        }

        g_strfreev(lines);
        g_free(contents);
        g_free(path);
        return 0;
    }

    g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
                "history: %s: invalid option", argv[1]);
    return 2;
}

static void
crsh_history_command_finalize(GObject *object)
{
    CrshHistoryCommand *self;

    self = CRSH_HISTORY_COMMAND(object);
    g_ptr_array_unref(self->entries);
    g_free(self->history_file);

    G_OBJECT_CLASS(crsh_history_command_parent_class)->finalize(object);
}

static void
crsh_history_command_class_init(CrshHistoryCommandClass *klass)
{
    GObjectClass *object_class;
    CrshCommandClass *cmd_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = crsh_history_command_finalize;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_history_command_run;
    cmd_class->get_name  = crsh_history_command_get_name;
    cmd_class->get_usage = crsh_history_command_get_usage;
    cmd_class->get_help  = crsh_history_command_get_help;
}

static void
crsh_history_command_init(CrshHistoryCommand *self)
{
    self->entries = g_ptr_array_new_with_free_func(g_free);
    self->history_file = NULL;
}

CrshHistoryCommand *
crsh_history_command_new(void)
{
    return g_object_new(CRSH_TYPE_HISTORY_COMMAND, NULL);
}

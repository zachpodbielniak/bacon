/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-set-command.c - set builtin: modify shell options */

#define CRSH_COMPILATION
#include "crsh-set-command.h"
#include "../crsh-types.h"

#include <string.h>

/**
 * SECTION:crsh-set-command
 * @title: CrshSetCommand
 * @short_description: The set builtin
 *
 * Modifies shell option flags.
 * - `set -e` enables errexit
 * - `set -x` enables xtrace
 * - `set -u` enables nounset
 * - `set -o pipefail` enables pipefail
 * - `set +e` / `set +x` / `set +u` disables the flag
 *
 * Flags are stored locally since CrshShell is not yet connected.
 * In a full shell, this would modify CrshShell's flags property.
 */

struct _CrshSetCommand
{
    CrshCommand parent_instance;
    guint       flags;
};

G_DEFINE_FINAL_TYPE(CrshSetCommand, crsh_set_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_set_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "set";
}

static const gchar *
crsh_set_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "set [-euxo option | +eux]";
}

static const gchar *
crsh_set_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "Set or unset shell options and positional parameters.";
}

static void
print_option(const gchar *name, gboolean on)
{
    g_print("%-15s %s\n", name, on ? "on" : "off");
}

static gint
crsh_set_command_run(CrshCommand  *cmd,
                     gint          argc,
                     gchar       **argv,
                     gpointer      shell,
                     GError      **error)
{
    CrshSetCommand *self;
    gint i;

    (void)shell;
    (void)error;

    self = CRSH_SET_COMMAND(cmd);

    if (argc < 2) {
        /* List all options */
        print_option("errexit", (self->flags & CRSH_FLAG_ERREXIT) != 0);
        print_option("nounset", (self->flags & CRSH_FLAG_NOUNSET) != 0);
        print_option("xtrace",  (self->flags & CRSH_FLAG_XTRACE) != 0);
        print_option("pipefail", (self->flags & CRSH_FLAG_PIPEFAIL) != 0);
        print_option("verbose", (self->flags & CRSH_FLAG_VERBOSE) != 0);
        print_option("noexec",  (self->flags & CRSH_FLAG_NOEXEC) != 0);
        return 0;
    }

    for (i = 1; i < argc; i++) {
        const gchar *arg;
        gboolean enable;

        arg = argv[i];

        if (arg[0] == '-') {
            enable = TRUE;
        } else if (arg[0] == '+') {
            enable = FALSE;
        } else {
            /* Positional parameter - not handled here */
            continue;
        }

        if (g_strcmp0(arg + 1, "o") == 0) {
            /* -o / +o option: next arg is option name */
            const gchar *opt;

            i++;
            if (i >= argc) {
                /* -o with no arg: list options */
                print_option("errexit", (self->flags & CRSH_FLAG_ERREXIT) != 0);
                print_option("nounset", (self->flags & CRSH_FLAG_NOUNSET) != 0);
                print_option("xtrace",  (self->flags & CRSH_FLAG_XTRACE) != 0);
                print_option("pipefail", (self->flags & CRSH_FLAG_PIPEFAIL) != 0);
                print_option("verbose", (self->flags & CRSH_FLAG_VERBOSE) != 0);
                print_option("noexec",  (self->flags & CRSH_FLAG_NOEXEC) != 0);
                return 0;
            }

            opt = argv[i];

            if (g_strcmp0(opt, "errexit") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_ERREXIT;
                else
                    self->flags &= ~CRSH_FLAG_ERREXIT;
            } else if (g_strcmp0(opt, "nounset") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_NOUNSET;
                else
                    self->flags &= ~CRSH_FLAG_NOUNSET;
            } else if (g_strcmp0(opt, "xtrace") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_XTRACE;
                else
                    self->flags &= ~CRSH_FLAG_XTRACE;
            } else if (g_strcmp0(opt, "pipefail") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_PIPEFAIL;
                else
                    self->flags &= ~CRSH_FLAG_PIPEFAIL;
            } else if (g_strcmp0(opt, "verbose") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_VERBOSE;
                else
                    self->flags &= ~CRSH_FLAG_VERBOSE;
            } else if (g_strcmp0(opt, "noexec") == 0) {
                if (enable)
                    self->flags |= CRSH_FLAG_NOEXEC;
                else
                    self->flags &= ~CRSH_FLAG_NOEXEC;
            } else {
                g_printerr("set: %s: invalid option name\n", opt);
                return 2;
            }
            continue;
        }

        /* Short options: -e, -x, -u, etc. */
        {
            const gchar *p;

            for (p = arg + 1; *p != '\0'; p++) {
                switch (*p) {
                case 'e':
                    if (enable)
                        self->flags |= CRSH_FLAG_ERREXIT;
                    else
                        self->flags &= ~CRSH_FLAG_ERREXIT;
                    break;
                case 'u':
                    if (enable)
                        self->flags |= CRSH_FLAG_NOUNSET;
                    else
                        self->flags &= ~CRSH_FLAG_NOUNSET;
                    break;
                case 'x':
                    if (enable)
                        self->flags |= CRSH_FLAG_XTRACE;
                    else
                        self->flags &= ~CRSH_FLAG_XTRACE;
                    break;
                case 'v':
                    if (enable)
                        self->flags |= CRSH_FLAG_VERBOSE;
                    else
                        self->flags &= ~CRSH_FLAG_VERBOSE;
                    break;
                case 'n':
                    if (enable)
                        self->flags |= CRSH_FLAG_NOEXEC;
                    else
                        self->flags &= ~CRSH_FLAG_NOEXEC;
                    break;
                default:
                    g_printerr("set: -%c: invalid option\n", *p);
                    return 2;
                }
            }
        }
    }

    return 0;
}

static void
crsh_set_command_class_init(CrshSetCommandClass *klass)
{
    CrshCommandClass *cmd_class;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_set_command_run;
    cmd_class->get_name  = crsh_set_command_get_name;
    cmd_class->get_usage = crsh_set_command_get_usage;
    cmd_class->get_help  = crsh_set_command_get_help;
}

static void
crsh_set_command_init(CrshSetCommand *self)
{
    self->flags = CRSH_FLAG_NONE;
}

CrshSetCommand *
crsh_set_command_new(void)
{
    return g_object_new(CRSH_TYPE_SET_COMMAND, NULL);
}

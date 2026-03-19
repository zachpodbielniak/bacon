/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-set-command.c - set builtin: modify shell options */

#define BACON_COMPILATION
#include "bacon-set-command.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <string.h>
#include <readline/readline.h>

/**
 * SECTION:bacon-set-command
 * @title: BaconSetCommand
 * @short_description: The set builtin
 *
 * Modifies shell option flags.
 * - `set -e` enables errexit
 * - `set -x` enables xtrace
 * - `set -u` enables nounset
 * - `set -o pipefail` enables pipefail
 * - `set +e` / `set +x` / `set +u` disables the flag
 *
 * Flags are stored locally since BaconShell is not yet connected.
 * In a full shell, this would modify BaconShell's flags property.
 */

struct _BaconSetCommand
{
    BaconCommand parent_instance;
    guint       flags;
};

G_DEFINE_FINAL_TYPE(BaconSetCommand, bacon_set_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_set_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "set";
}

static const gchar *
bacon_set_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "set [-abCefhHmnoPuvx | -o option | +abCefhHmnoPuvx]";
}

static const gchar *
bacon_set_command_get_help(BaconCommand *cmd)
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
bacon_set_command_run(BaconCommand  *cmd,
                     gint          argc,
                     gchar       **argv,
                     gpointer      shell,
                     GError      **error)
{
    BaconSetCommand *self;
    gint i;

    (void)shell;
    (void)error;

    self = BACON_SET_COMMAND(cmd);

    if (argc < 2) {
        /* List all options */
        print_option("allexport",  (self->flags & BACON_FLAG_ALLEXPORT) != 0);
        print_option("checkjobs",  (self->flags & BACON_FLAG_CHECKJOBS) != 0);
        print_option("dotglob",    (self->flags & BACON_FLAG_DOTGLOB) != 0);
        print_option("emacs",
                      rl_editing_mode == 1);
        print_option("errexit",    (self->flags & BACON_FLAG_ERREXIT) != 0);
        print_option("extglob",    (self->flags & BACON_FLAG_EXTGLOB) != 0);
        print_option("failglob",   (self->flags & BACON_FLAG_FAILGLOB) != 0);
        print_option("globstar",   (self->flags & BACON_FLAG_GLOBSTAR) != 0);
        print_option("hashall",    (self->flags & BACON_FLAG_HASHALL) != 0);
        print_option("histexpand", (self->flags & BACON_FLAG_HISTEXPAND) != 0);
        print_option("ignoreeof",  (self->flags & BACON_FLAG_IGNOREEOF) != 0);
        print_option("lastpipe",   (self->flags & BACON_FLAG_LASTPIPE) != 0);
        print_option("monitor",    (self->flags & BACON_FLAG_MONITOR) != 0);
        print_option("nocaseglob", (self->flags & BACON_FLAG_NOCASEGLOB) != 0);
        print_option("noclobber",  (self->flags & BACON_FLAG_NOCLOBBER) != 0);
        print_option("noexec",     (self->flags & BACON_FLAG_NOEXEC) != 0);
        print_option("noglob",     (self->flags & BACON_FLAG_NOGLOB) != 0);
        print_option("notify",     (self->flags & BACON_FLAG_NOTIFY) != 0);
        print_option("nounset",    (self->flags & BACON_FLAG_NOUNSET) != 0);
        print_option("nullglob",   (self->flags & BACON_FLAG_NULLGLOB) != 0);
        print_option("physical",   (self->flags & BACON_FLAG_PHYSICAL) != 0);
        print_option("pipefail",   (self->flags & BACON_FLAG_PIPEFAIL) != 0);
        print_option("verbose",    (self->flags & BACON_FLAG_VERBOSE) != 0);
        print_option("vi",
                      rl_editing_mode == 0);
        print_option("xtrace",     (self->flags & BACON_FLAG_XTRACE) != 0);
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
                print_option("allexport",  (self->flags & BACON_FLAG_ALLEXPORT) != 0);
                print_option("checkjobs",  (self->flags & BACON_FLAG_CHECKJOBS) != 0);
                print_option("dotglob",    (self->flags & BACON_FLAG_DOTGLOB) != 0);
                print_option("emacs",
                              rl_editing_mode == 1);
                print_option("errexit",    (self->flags & BACON_FLAG_ERREXIT) != 0);
                print_option("extglob",    (self->flags & BACON_FLAG_EXTGLOB) != 0);
                print_option("failglob",   (self->flags & BACON_FLAG_FAILGLOB) != 0);
                print_option("globstar",   (self->flags & BACON_FLAG_GLOBSTAR) != 0);
                print_option("hashall",    (self->flags & BACON_FLAG_HASHALL) != 0);
                print_option("histexpand", (self->flags & BACON_FLAG_HISTEXPAND) != 0);
                print_option("ignoreeof",  (self->flags & BACON_FLAG_IGNOREEOF) != 0);
                print_option("lastpipe",   (self->flags & BACON_FLAG_LASTPIPE) != 0);
                print_option("monitor",    (self->flags & BACON_FLAG_MONITOR) != 0);
                print_option("nocaseglob", (self->flags & BACON_FLAG_NOCASEGLOB) != 0);
                print_option("noclobber",  (self->flags & BACON_FLAG_NOCLOBBER) != 0);
                print_option("noexec",     (self->flags & BACON_FLAG_NOEXEC) != 0);
                print_option("noglob",     (self->flags & BACON_FLAG_NOGLOB) != 0);
                print_option("notify",     (self->flags & BACON_FLAG_NOTIFY) != 0);
                print_option("nounset",    (self->flags & BACON_FLAG_NOUNSET) != 0);
                print_option("nullglob",   (self->flags & BACON_FLAG_NULLGLOB) != 0);
                print_option("physical",   (self->flags & BACON_FLAG_PHYSICAL) != 0);
                print_option("pipefail",   (self->flags & BACON_FLAG_PIPEFAIL) != 0);
                print_option("verbose",    (self->flags & BACON_FLAG_VERBOSE) != 0);
                print_option("vi",
                              rl_editing_mode == 0);
                print_option("xtrace",     (self->flags & BACON_FLAG_XTRACE) != 0);
                return 0;
            }

            opt = argv[i];

            if (g_strcmp0(opt, "allexport") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_ALLEXPORT;
                else
                    self->flags &= ~BACON_FLAG_ALLEXPORT;
            } else if (g_strcmp0(opt, "checkjobs") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_CHECKJOBS;
                else
                    self->flags &= ~BACON_FLAG_CHECKJOBS;
            } else if (g_strcmp0(opt, "dotglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_DOTGLOB;
                else
                    self->flags &= ~BACON_FLAG_DOTGLOB;
            } else if (g_strcmp0(opt, "errexit") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_ERREXIT;
                else
                    self->flags &= ~BACON_FLAG_ERREXIT;
            } else if (g_strcmp0(opt, "extglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_EXTGLOB;
                else
                    self->flags &= ~BACON_FLAG_EXTGLOB;
            } else if (g_strcmp0(opt, "failglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_FAILGLOB;
                else
                    self->flags &= ~BACON_FLAG_FAILGLOB;
            } else if (g_strcmp0(opt, "globstar") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_GLOBSTAR;
                else
                    self->flags &= ~BACON_FLAG_GLOBSTAR;
            } else if (g_strcmp0(opt, "hashall") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_HASHALL;
                else
                    self->flags &= ~BACON_FLAG_HASHALL;
            } else if (g_strcmp0(opt, "histexpand") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_HISTEXPAND;
                else
                    self->flags &= ~BACON_FLAG_HISTEXPAND;
            } else if (g_strcmp0(opt, "ignoreeof") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_IGNOREEOF;
                else
                    self->flags &= ~BACON_FLAG_IGNOREEOF;
            } else if (g_strcmp0(opt, "lastpipe") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_LASTPIPE;
                else
                    self->flags &= ~BACON_FLAG_LASTPIPE;
            } else if (g_strcmp0(opt, "monitor") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_MONITOR;
                else
                    self->flags &= ~BACON_FLAG_MONITOR;
            } else if (g_strcmp0(opt, "nocaseglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOCASEGLOB;
                else
                    self->flags &= ~BACON_FLAG_NOCASEGLOB;
            } else if (g_strcmp0(opt, "noclobber") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOCLOBBER;
                else
                    self->flags &= ~BACON_FLAG_NOCLOBBER;
            } else if (g_strcmp0(opt, "noexec") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOEXEC;
                else
                    self->flags &= ~BACON_FLAG_NOEXEC;
            } else if (g_strcmp0(opt, "noglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOGLOB;
                else
                    self->flags &= ~BACON_FLAG_NOGLOB;
            } else if (g_strcmp0(opt, "notify") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOTIFY;
                else
                    self->flags &= ~BACON_FLAG_NOTIFY;
            } else if (g_strcmp0(opt, "nounset") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NOUNSET;
                else
                    self->flags &= ~BACON_FLAG_NOUNSET;
            } else if (g_strcmp0(opt, "nullglob") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_NULLGLOB;
                else
                    self->flags &= ~BACON_FLAG_NULLGLOB;
            } else if (g_strcmp0(opt, "physical") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_PHYSICAL;
                else
                    self->flags &= ~BACON_FLAG_PHYSICAL;
            } else if (g_strcmp0(opt, "pipefail") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_PIPEFAIL;
                else
                    self->flags &= ~BACON_FLAG_PIPEFAIL;
            } else if (g_strcmp0(opt, "verbose") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_VERBOSE;
                else
                    self->flags &= ~BACON_FLAG_VERBOSE;
            } else if (g_strcmp0(opt, "xtrace") == 0) {
                if (enable)
                    self->flags |= BACON_FLAG_XTRACE;
                else
                    self->flags &= ~BACON_FLAG_XTRACE;
            } else if (g_strcmp0(opt, "vi") == 0) {
                if (enable)
                    rl_variable_bind("editing-mode", "vi");
                else
                    rl_variable_bind("editing-mode", "emacs");
            } else if (g_strcmp0(opt, "emacs") == 0) {
                if (enable)
                    rl_variable_bind("editing-mode", "emacs");
                else
                    rl_variable_bind("editing-mode", "vi");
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
                case 'a':
                    if (enable)
                        self->flags |= BACON_FLAG_ALLEXPORT;
                    else
                        self->flags &= ~BACON_FLAG_ALLEXPORT;
                    break;
                case 'b':
                    if (enable)
                        self->flags |= BACON_FLAG_NOTIFY;
                    else
                        self->flags &= ~BACON_FLAG_NOTIFY;
                    break;
                case 'C':
                    if (enable)
                        self->flags |= BACON_FLAG_NOCLOBBER;
                    else
                        self->flags &= ~BACON_FLAG_NOCLOBBER;
                    break;
                case 'e':
                    if (enable)
                        self->flags |= BACON_FLAG_ERREXIT;
                    else
                        self->flags &= ~BACON_FLAG_ERREXIT;
                    break;
                case 'f':
                    if (enable)
                        self->flags |= BACON_FLAG_NOGLOB;
                    else
                        self->flags &= ~BACON_FLAG_NOGLOB;
                    break;
                case 'h':
                    if (enable)
                        self->flags |= BACON_FLAG_HASHALL;
                    else
                        self->flags &= ~BACON_FLAG_HASHALL;
                    break;
                case 'H':
                    if (enable)
                        self->flags |= BACON_FLAG_HISTEXPAND;
                    else
                        self->flags &= ~BACON_FLAG_HISTEXPAND;
                    break;
                case 'm':
                    if (enable)
                        self->flags |= BACON_FLAG_MONITOR;
                    else
                        self->flags &= ~BACON_FLAG_MONITOR;
                    break;
                case 'n':
                    if (enable)
                        self->flags |= BACON_FLAG_NOEXEC;
                    else
                        self->flags &= ~BACON_FLAG_NOEXEC;
                    break;
                case 'P':
                    if (enable)
                        self->flags |= BACON_FLAG_PHYSICAL;
                    else
                        self->flags &= ~BACON_FLAG_PHYSICAL;
                    break;
                case 'u':
                    if (enable)
                        self->flags |= BACON_FLAG_NOUNSET;
                    else
                        self->flags &= ~BACON_FLAG_NOUNSET;
                    break;
                case 'v':
                    if (enable)
                        self->flags |= BACON_FLAG_VERBOSE;
                    else
                        self->flags &= ~BACON_FLAG_VERBOSE;
                    break;
                case 'x':
                    if (enable)
                        self->flags |= BACON_FLAG_XTRACE;
                    else
                        self->flags &= ~BACON_FLAG_XTRACE;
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
bacon_set_command_class_init(BaconSetCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_set_command_run;
    cmd_class->get_name  = bacon_set_command_get_name;
    cmd_class->get_usage = bacon_set_command_get_usage;
    cmd_class->get_help  = bacon_set_command_get_help;
}

static void
bacon_set_command_init(BaconSetCommand *self)
{
    self->flags = BACON_FLAG_NONE;
}

BaconSetCommand *
bacon_set_command_new(void)
{
    return g_object_new(BACON_TYPE_SET_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-cd-command.c - cd builtin: change working directory */

#define BACON_COMPILATION
#include "bacon-cd-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>
#include <unistd.h>
#include <errno.h>

/**
 * SECTION:bacon-cd-command
 * @title: BaconCdCommand
 * @short_description: The cd builtin
 *
 * Changes the shell's current working directory.
 * - `cd` with no args goes to $HOME
 * - `cd -` goes to $OLDPWD
 * - `cd dir` goes to dir
 */

struct _BaconCdCommand
{
    BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconCdCommand, bacon_cd_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_cd_command_get_name(BaconCommand *cmd)
{
    (void)cmd;
    return "cd";
}

static const gchar *
bacon_cd_command_get_usage(BaconCommand *cmd)
{
    (void)cmd;
    return "cd [dir | -]";
}

static const gchar *
bacon_cd_command_get_help(BaconCommand *cmd)
{
    (void)cmd;
    return "Change the current working directory.";
}

static gint
bacon_cd_command_run(BaconCommand  *cmd,
                    gint          argc,
                    gchar       **argv,
                    gpointer      shell_ptr,
                    GError      **error)
{
    BaconShell *shell;
    BaconEnvironment *env;
    const gchar *target;
    const gchar *home;
    const gchar *oldpwd;
    gchar *cwd_before;
    gchar *old_cwd_for_hook;

    (void)cmd;

    shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
    env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

    cwd_before = g_get_current_dir();

    if (argc < 2 || argv[1] == NULL) {
        /* cd with no args -> HOME */
        home = (env != NULL) ? bacon_environment_get(env, "HOME")
                             : g_getenv("HOME");
        if (home == NULL) {
            g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                        "cd: HOME not set");
            g_free(cwd_before);
            return 1;
        }
        target = home;
    } else if (g_strcmp0(argv[1], "-") == 0) {
        /* cd - -> OLDPWD */
        oldpwd = (env != NULL) ? bacon_environment_get(env, "OLDPWD")
                               : g_getenv("OLDPWD");
        if (oldpwd == NULL) {
            g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                        "cd: OLDPWD not set");
            g_free(cwd_before);
            return 1;
        }
        target = oldpwd;
        /* Print the directory we're going to, like bash */
        g_print("%s\n", target);
    } else {
        target = argv[1];
    }

    if (chdir(target) != 0) {
        /*
         * CDPATH: if target is relative and doesn't start with . or ..,
         * search $CDPATH directories for a match.
         */
        gboolean found = FALSE;

        if (target[0] != '/' && target[0] != '.' &&
            !(target[0] == '.' && target[1] == '.'))
        {
            const gchar *cdpath;

            cdpath = (env != NULL) ? bacon_environment_get(env, "CDPATH")
                                   : g_getenv("CDPATH");
            if (cdpath != NULL && cdpath[0] != '\0') {
                gchar **dirs;
                gint i;

                dirs = g_strsplit(cdpath, ":", -1);
                for (i = 0; dirs[i] != NULL; i++) {
                    gchar *try_path;

                    if (dirs[i][0] == '\0')
                        try_path = g_strdup(target);
                    else
                        try_path = g_build_filename(dirs[i], target, NULL);

                    if (chdir(try_path) == 0) {
                        /* Print the resolved path like bash does */
                        gchar *resolved;

                        resolved = g_get_current_dir();
                        g_print("%s\n", resolved);
                        g_free(resolved);
                        g_free(try_path);
                        found = TRUE;
                        break;
                    }
                    g_free(try_path);
                }
                g_strfreev(dirs);
            }
        }

        if (!found) {
            g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                        "cd: %s: %s", target, g_strerror(errno));
            g_free(cwd_before);
            return 1;
        }
    }

    /* Update OLDPWD and PWD */
    if (env != NULL) {
        gchar *new_cwd;

        bacon_environment_set(env, "OLDPWD", cwd_before);
        new_cwd = g_get_current_dir();
        bacon_environment_set(env, "PWD", new_cwd);
        g_free(new_cwd);
    }
    g_setenv("OLDPWD", cwd_before, TRUE);
    old_cwd_for_hook = cwd_before;

    {
        gchar *new_cwd;

        new_cwd = g_get_current_dir();
        g_setenv("PWD", new_cwd, TRUE);

        /* Announce the change so BaconDirectoryHook modules (direnv,
         * git) see it; nothing else notices a chdir(). */
        if (shell != NULL)
            bacon_shell_notify_directory_changed(shell, old_cwd_for_hook,
                                                 new_cwd);
        g_free(new_cwd);
        g_free(old_cwd_for_hook);
    }

    return 0;
}

static void
bacon_cd_command_class_init(BaconCdCommandClass *klass)
{
    BaconCommandClass *cmd_class;

    cmd_class = BACON_COMMAND_CLASS(klass);
    cmd_class->run       = bacon_cd_command_run;
    cmd_class->get_name  = bacon_cd_command_get_name;
    cmd_class->get_usage = bacon_cd_command_get_usage;
    cmd_class->get_help  = bacon_cd_command_get_help;
}

static void
bacon_cd_command_init(BaconCdCommand *self)
{
    (void)self;
}

BaconCdCommand *
bacon_cd_command_new(void)
{
    return g_object_new(BACON_TYPE_CD_COMMAND, NULL);
}

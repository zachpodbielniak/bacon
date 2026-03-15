/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-cd-command.c - cd builtin: change working directory */

#define CRSH_COMPILATION
#include "crsh-cd-command.h"
#include "../core/crsh-shell.h"
#include "../core/crsh-environment.h"
#include "../crsh-types.h"

#include <string.h>
#include <unistd.h>
#include <errno.h>

/**
 * SECTION:crsh-cd-command
 * @title: CrshCdCommand
 * @short_description: The cd builtin
 *
 * Changes the shell's current working directory.
 * - `cd` with no args goes to $HOME
 * - `cd -` goes to $OLDPWD
 * - `cd dir` goes to dir
 */

struct _CrshCdCommand
{
    CrshCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(CrshCdCommand, crsh_cd_command, CRSH_TYPE_COMMAND)

static const gchar *
crsh_cd_command_get_name(CrshCommand *cmd)
{
    (void)cmd;
    return "cd";
}

static const gchar *
crsh_cd_command_get_usage(CrshCommand *cmd)
{
    (void)cmd;
    return "cd [dir | -]";
}

static const gchar *
crsh_cd_command_get_help(CrshCommand *cmd)
{
    (void)cmd;
    return "Change the current working directory.";
}

static gint
crsh_cd_command_run(CrshCommand  *cmd,
                    gint          argc,
                    gchar       **argv,
                    gpointer      shell_ptr,
                    GError      **error)
{
    CrshShell *shell;
    CrshEnvironment *env;
    const gchar *target;
    const gchar *home;
    const gchar *oldpwd;
    gchar *cwd_before;

    (void)cmd;

    shell = (shell_ptr != NULL) ? CRSH_SHELL(shell_ptr) : NULL;
    env = (shell != NULL) ? crsh_shell_get_environment(shell) : NULL;

    cwd_before = g_get_current_dir();

    if (argc < 2 || argv[1] == NULL) {
        /* cd with no args -> HOME */
        home = (env != NULL) ? crsh_environment_get(env, "HOME")
                             : g_getenv("HOME");
        if (home == NULL) {
            g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
                        "cd: HOME not set");
            g_free(cwd_before);
            return 1;
        }
        target = home;
    } else if (g_strcmp0(argv[1], "-") == 0) {
        /* cd - -> OLDPWD */
        oldpwd = (env != NULL) ? crsh_environment_get(env, "OLDPWD")
                               : g_getenv("OLDPWD");
        if (oldpwd == NULL) {
            g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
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
        g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
                    "cd: %s: %s", target, g_strerror(errno));
        g_free(cwd_before);
        return 1;
    }

    /* Update OLDPWD and PWD */
    if (env != NULL) {
        gchar *new_cwd;

        crsh_environment_set(env, "OLDPWD", cwd_before);
        new_cwd = g_get_current_dir();
        crsh_environment_set(env, "PWD", new_cwd);
        g_free(new_cwd);
    }
    g_setenv("OLDPWD", cwd_before, TRUE);
    g_free(cwd_before);

    {
        gchar *new_cwd;

        new_cwd = g_get_current_dir();
        g_setenv("PWD", new_cwd, TRUE);
        g_free(new_cwd);
    }

    return 0;
}

static void
crsh_cd_command_class_init(CrshCdCommandClass *klass)
{
    CrshCommandClass *cmd_class;

    cmd_class = CRSH_COMMAND_CLASS(klass);
    cmd_class->run       = crsh_cd_command_run;
    cmd_class->get_name  = crsh_cd_command_get_name;
    cmd_class->get_usage = crsh_cd_command_get_usage;
    cmd_class->get_help  = crsh_cd_command_get_help;
}

static void
crsh_cd_command_init(CrshCdCommand *self)
{
    (void)self;
}

CrshCdCommand *
crsh_cd_command_new(void)
{
    return g_object_new(CRSH_TYPE_CD_COMMAND, NULL);
}

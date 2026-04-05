/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - bacon entry point */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#include "bacon-types.h"
#include "core/bacon-shell.h"
#include "core/bacon-config.h"
#include "core/bacon-environment.h"
#include "core/bacon-parser.h"
#include "core/bacon-pipeline.h"
#include "core/bacon-pipeline-stage.h"
#include "boxed/bacon-redirection.h"
#include "commands/bacon-cd-command.h"
#include "commands/bacon-export-command.h"
#include "commands/bacon-alias-command.h"
#include "commands/bacon-source-command.h"
#include "commands/bacon-history-command.h"
#include "commands/bacon-jobs-command.h"
#include "commands/bacon-type-command.h"
#include "commands/bacon-set-command.h"
#include "commands/bacon-exit-command.h"
#include "commands/bacon-echo-command.h"
#include "commands/bacon-printf-command.h"
#include "commands/bacon-read-command.h"
#include "commands/bacon-test-command.h"
#include "commands/bacon-eval-command.h"
#include "commands/bacon-trap-command.h"
#include "commands/bacon-wait-command.h"
#include "commands/bacon-unalias-command.h"
#include "commands/bacon-umask-command.h"
#include "commands/bacon-pwd-command.h"
#include "commands/bacon-pushd-command.h"
#include "commands/bacon-unset-command.h"
#include "commands/bacon-command-command.h"
#include "commands/bacon-true-command.h"
#include "commands/bacon-false-command.h"
#include "commands/bacon-shift-command.h"
#include "commands/bacon-exec-command.h"
#include "commands/bacon-hash-command.h"
#include "commands/bacon-let-command.h"
#include "commands/bacon-help-command.h"
#include "commands/bacon-bg-command.h"
#include "commands/bacon-fg-command.h"
#include "commands/bacon-kill-command.h"
#include "commands/bacon-disown-command.h"
#include "commands/bacon-builtin-command.h"
#include "commands/bacon-getopts-command.h"
#include "commands/bacon-declare-command.h"
#include "commands/bacon-readonly-command.h"
#include "commands/bacon-local-command.h"
#include "commands/bacon-return-command.h"
#include "commands/bacon-break-command.h"
#include "commands/bacon-continue-command.h"
#include "commands/bacon-bind-command.h"
#include "module/bacon-module-manager.h"
#include "boxed/bacon-token.h"

/* Version info */
#ifndef BACON_VERSION
#define BACON_VERSION "0.1.0"
#endif

/* --- Command-line option variables --- */

static gchar   *opt_command       = NULL;
static gboolean opt_interactive   = FALSE;
static gboolean opt_login         = FALSE;
static gboolean opt_xtrace        = FALSE;
static gboolean opt_errexit       = FALSE;
static gboolean opt_nounset       = FALSE;
static gchar   *opt_set_option    = NULL;
static gboolean opt_posix         = FALSE;
static gboolean opt_norc          = FALSE;
static gchar   *opt_gdb_script    = NULL;
static gchar   *opt_generate_c    = NULL;
static gchar   *opt_dump_tokens   = NULL;
static gchar   *opt_dump_ast      = NULL;
static gchar   *opt_module_dir    = NULL;
static gboolean opt_version       = FALSE;
static gboolean opt_license       = FALSE;
static gboolean opt_banner        = FALSE;

static GOptionEntry option_entries[] = {
    {
        "command", 'c', 0, G_OPTION_ARG_STRING, &opt_command,
        "Execute COMMAND and exit", "COMMAND"
    },
    {
        "interactive", 'i', 0, G_OPTION_ARG_NONE, &opt_interactive,
        "Force interactive mode", NULL
    },
    {
        "login", 'l', 0, G_OPTION_ARG_NONE, &opt_login,
        "Login shell mode", NULL
    },
    {
        "xtrace", 'x', 0, G_OPTION_ARG_NONE, &opt_xtrace,
        "Print commands before execution", NULL
    },
    {
        "errexit", 'e', 0, G_OPTION_ARG_NONE, &opt_errexit,
        "Exit on error", NULL
    },
    {
        "nounset", 'u', 0, G_OPTION_ARG_NONE, &opt_nounset,
        "Error on undefined variables", NULL
    },
    {
        "set", 'o', 0, G_OPTION_ARG_STRING, &opt_set_option,
        "Set shell option (pipefail, etc.)", "OPTION"
    },
    {
        "posix", 0, 0, G_OPTION_ARG_NONE, &opt_posix,
        "POSIX compatibility mode", NULL
    },
    {
        "norc", 0, 0, G_OPTION_ARG_NONE, &opt_norc,
        "Don't read RC files", NULL
    },
    {
        "gdb", 0, 0, G_OPTION_ARG_STRING, &opt_gdb_script,
        "Compile C script with debug symbols and launch under gdb", "SCRIPT"
    },
    {
        "generate-c", 0, 0, G_OPTION_ARG_STRING, &opt_generate_c,
        "Generate intermediate C code and print it", "NAME"
    },
    {
        "dump-tokens", 0, 0, G_OPTION_ARG_STRING, &opt_dump_tokens,
        "Tokenize and dump tokens (debugging)", "LINE"
    },
    {
        "dump-ast", 0, 0, G_OPTION_ARG_STRING, &opt_dump_ast,
        "Parse and dump AST (debugging)", "LINE"
    },
    {
        "module-dir", 'M', 0, G_OPTION_ARG_STRING, &opt_module_dir,
        "Add module search path", "PATH"
    },
    {
        "version", 'v', 0, G_OPTION_ARG_NONE, &opt_version,
        "Show version", NULL
    },
    {
        "license", 0, 0, G_OPTION_ARG_NONE, &opt_license,
        "Show license", NULL
    },
    {
        "banner", 0, 0, G_OPTION_ARG_NONE, &opt_banner,
        "Print startup banner", NULL
    },
    { NULL }
};

/* --- Signal handling --- */

static volatile sig_atomic_t sigint_received = 0;
static volatile sig_atomic_t sigchld_received = 0;

static void
handle_sigint(int signo)
{
    (void)signo;
    sigint_received = 1;
    /* Don't exit the shell; just interrupt current input */
}

static void
handle_sigchld(int signo)
{
    int saved_errno;

    (void)signo;
    saved_errno = errno;
    sigchld_received = 1;
    errno = saved_errno;
}

static void
handle_sigtstp(int signo)
{
    (void)signo;
    /* Ignore SIGTSTP in the shell itself; only children get stopped */
}

static void
setup_signals(void)
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    /* SIGINT: interrupt current line, don't exit shell */
    sa.sa_handler = handle_sigint;
    sigaction(SIGINT, &sa, NULL);

    /* SIGCHLD: reap background jobs */
    sa.sa_handler = handle_sigchld;
    sa.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sa, NULL);

    /* SIGTSTP: ignore in the shell */
    sa.sa_handler = handle_sigtstp;
    sa.sa_flags = 0;
    sigaction(SIGTSTP, &sa, NULL);

    /*
     * SIGTTIN / SIGTTOU: must be ignored in interactive shells.
     * Without this, the shell is STOPPED by SIGTTOU when it calls
     * tcsetpgrp() to reclaim terminal control after a foreground
     * child exits (the shell is in a background group at that point).
     */
    sa.sa_handler = SIG_IGN;
    sigaction(SIGTTIN, &sa, NULL);
    sigaction(SIGTTOU, &sa, NULL);

    /* SIGQUIT: ignore in interactive shell (let children handle it) */
    sigaction(SIGQUIT, &sa, NULL);

    /* SIGHUP: use default for now (terminate) */
}

/* --- Detect login shell --- */

static gboolean
is_login_shell(const gchar *argv0)
{
    if (argv0 == NULL)
        return FALSE;
    return (argv0[0] == '-');
}

/* --- Register all builtins on a BaconShell --- */

static void
register_builtins(BaconShell *shell)
{
    BaconCommand *cmd;

    cmd = BACON_COMMAND(bacon_cd_command_new());
    bacon_shell_register_builtin(shell, "cd", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_export_command_new());
    bacon_shell_register_builtin(shell, "export", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_alias_command_new());
    bacon_shell_register_builtin(shell, "alias", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_source_command_new());
    bacon_shell_register_builtin(shell, "source", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_source_command_new());
    bacon_shell_register_builtin(shell, ".", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_history_command_new());
    bacon_shell_register_builtin(shell, "history", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_jobs_command_new());
    bacon_shell_register_builtin(shell, "jobs", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_type_command_new());
    bacon_shell_register_builtin(shell, "type", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_set_command_new());
    bacon_shell_register_builtin(shell, "set", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_exit_command_new());
    bacon_shell_register_builtin(shell, "exit", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_echo_command_new());
    bacon_shell_register_builtin(shell, "echo", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_printf_command_new());
    bacon_shell_register_builtin(shell, "printf", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_read_command_new());
    bacon_shell_register_builtin(shell, "read", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_test_command_new());
    bacon_shell_register_builtin(shell, "test", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_test_command_new());
    bacon_shell_register_builtin(shell, "[", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_eval_command_new());
    bacon_shell_register_builtin(shell, "eval", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_trap_command_new());
    bacon_shell_register_builtin(shell, "trap", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_wait_command_new());
    bacon_shell_register_builtin(shell, "wait", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_unalias_command_new());
    bacon_shell_register_builtin(shell, "unalias", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_umask_command_new());
    bacon_shell_register_builtin(shell, "umask", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_pwd_command_new());
    bacon_shell_register_builtin(shell, "pwd", cmd);
    g_object_unref(cmd);

    /* pushd/popd/dirs share one instance so they share the dir stack */
    cmd = BACON_COMMAND(bacon_pushd_command_new());
    bacon_shell_register_builtin(shell, "pushd", cmd);
    bacon_shell_register_builtin(shell, "popd", cmd);
    bacon_shell_register_builtin(shell, "dirs", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_unset_command_new());
    bacon_shell_register_builtin(shell, "unset", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_command_command_new());
    bacon_shell_register_builtin(shell, "command", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_true_command_new());
    bacon_shell_register_builtin(shell, "true", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_true_command_new());
    bacon_shell_register_builtin(shell, ":", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_false_command_new());
    bacon_shell_register_builtin(shell, "false", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_shift_command_new());
    bacon_shell_register_builtin(shell, "shift", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_exec_command_new());
    bacon_shell_register_builtin(shell, "exec", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_hash_command_new());
    bacon_shell_register_builtin(shell, "hash", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_let_command_new());
    bacon_shell_register_builtin(shell, "let", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_help_command_new());
    bacon_shell_register_builtin(shell, "help", cmd);
    g_object_unref(cmd);

    /* Job control */
    cmd = BACON_COMMAND(bacon_bg_command_new());
    bacon_shell_register_builtin(shell, "bg", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_fg_command_new());
    bacon_shell_register_builtin(shell, "fg", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_kill_command_new());
    bacon_shell_register_builtin(shell, "kill", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_disown_command_new());
    bacon_shell_register_builtin(shell, "disown", cmd);
    g_object_unref(cmd);

    /* Variable management */
    cmd = BACON_COMMAND(bacon_declare_command_new());
    bacon_shell_register_builtin(shell, "declare", cmd);
    bacon_shell_register_builtin(shell, "typeset", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_readonly_command_new());
    bacon_shell_register_builtin(shell, "readonly", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_local_command_new());
    bacon_shell_register_builtin(shell, "local", cmd);
    g_object_unref(cmd);

    /* Flow control */
    cmd = BACON_COMMAND(bacon_return_command_new());
    bacon_shell_register_builtin(shell, "return", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_break_command_new());
    bacon_shell_register_builtin(shell, "break", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_continue_command_new());
    bacon_shell_register_builtin(shell, "continue", cmd);
    g_object_unref(cmd);

    /* Readline bindings */
    cmd = BACON_COMMAND(bacon_bind_command_new());
    bacon_shell_register_builtin(shell, "bind", cmd);
    g_object_unref(cmd);

    /* Misc */
    cmd = BACON_COMMAND(bacon_builtin_command_new());
    bacon_shell_register_builtin(shell, "builtin", cmd);
    g_object_unref(cmd);

    cmd = BACON_COMMAND(bacon_getopts_command_new());
    bacon_shell_register_builtin(shell, "getopts", cmd);
    g_object_unref(cmd);
}

/* --- Create and configure shell instance --- */

static BaconShell *
create_shell(guint flags)
{
    BaconShell *shell;

    shell = bacon_shell_new((BaconFlags)flags);
    bacon_shell_register_default_builtins(shell);

    /* Load modules from default and user-specified directories */
    {
        BaconModuleManager *mm;

        mm = bacon_shell_get_module_manager(shell);

        /* Load from build directory during development */
#ifdef BACON_DEV_MODULE_DIR
        if (g_file_test(BACON_DEV_MODULE_DIR, G_FILE_TEST_IS_DIR))
            bacon_module_manager_load_from_directory(mm, BACON_DEV_MODULE_DIR);
#endif

        /* Load from installed location (skip if same as dev dir) */
#ifdef BACON_MODULEDIR
        {
            gboolean skip_sys = FALSE;

#ifdef BACON_DEV_MODULE_DIR
            {
                g_autofree gchar *dev_real =
                    realpath(BACON_DEV_MODULE_DIR, NULL);
                g_autofree gchar *sys_real =
                    realpath(BACON_MODULEDIR, NULL);
                if (dev_real && sys_real &&
                    g_strcmp0(dev_real, sys_real) == 0)
                    skip_sys = TRUE;
            }
#endif
            if (!skip_sys &&
                g_file_test(BACON_MODULEDIR, G_FILE_TEST_IS_DIR))
                bacon_module_manager_load_from_directory(mm, BACON_MODULEDIR);
        }
#endif

        /* Load from user-specified directory (skip if same as a
         * previously-loaded path to avoid duplicate warnings). */
        if (opt_module_dir != NULL) {
            g_autofree gchar *opt_real =
                realpath(opt_module_dir, NULL);
            gboolean dup = FALSE;

#ifdef BACON_DEV_MODULE_DIR
            {
                g_autofree gchar *dev_real =
                    realpath(BACON_DEV_MODULE_DIR, NULL);
                if (dev_real && opt_real &&
                    g_strcmp0(dev_real, opt_real) == 0)
                    dup = TRUE;
            }
#endif
#ifdef BACON_MODULEDIR
            if (!dup) {
                g_autofree gchar *sys_real =
                    realpath(BACON_MODULEDIR, NULL);
                if (sys_real && opt_real &&
                    g_strcmp0(sys_real, opt_real) == 0)
                    dup = TRUE;
            }
#endif
            if (!dup)
                bacon_module_manager_load_from_directory(mm, opt_module_dir);
        }

        /* Activate all loaded modules */
        bacon_module_manager_activate_all(mm);
    }

    return shell;
}

/* --- RC file sourcing --- */

static void
source_rc_file(BaconShell *shell, const gchar *path)
{
    GError *err = NULL;

    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        if (!bacon_shell_source_file(shell, path, &err)) {
            g_warning("bacon: error sourcing %s: %s", path, err->message);
            g_error_free(err);
        }
    }
}

static void
source_login_rc_files(BaconShell *shell)
{
    const gchar *home;
    gchar *path;

    home = g_get_home_dir();

    /* User profile: ~/.bacon_profile takes priority over ~/.profile */
    path = g_build_filename(home, ".bacon_profile", NULL);
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        source_rc_file(shell, path);
    } else {
        gchar *profile;

        profile = g_build_filename(home, ".profile", NULL);
        source_rc_file(shell, profile);
        g_free(profile);
    }
    g_free(path);

    /* Always source ~/.baconrc for login shells too */
    path = g_build_filename(home, ".baconrc", NULL);
    source_rc_file(shell, path);
    g_free(path);
}

static void
source_interactive_rc_files(BaconShell *shell)
{
    const gchar *home;
    gchar *path;

    home = g_get_home_dir();

    path = g_build_filename(home, ".baconrc", NULL);
    source_rc_file(shell, path);
    g_free(path);
}

static void
source_noninteractive_rc_files(BaconShell *shell)
{
    const gchar *bacon_env;

    bacon_env = g_getenv("BACON_ENV");
    if (bacon_env != NULL) {
        source_rc_file(shell, bacon_env);
    }
}

/* --- Import aliases from bash's .bashrc --- */

static void
import_bashrc_aliases(BaconShell *shell)
{
    BaconConfig *config;
    gchar *output = NULL;
    gchar **lines;
    gchar **iter;
    gint status;
    gchar *child_argv[6];
    GSpawnFlags flags;

    config = bacon_shell_get_config(shell);
    if (!bacon_config_get_bool(config, "source_bashrc"))
        return;

    /* Spawn an interactive login bash to source .bashrc + /etc/profile.d/,
     * then dump all aliases.
     *
     * Key flags:
     * - G_SPAWN_CHILD_INHERITS_STDIN: child gets parent's tty on stdin,
     *   so [ -t 0 ] checks in profile.d scripts (e.g. colorls.sh) pass.
     * - --login: sources /etc/profile then profile.d scripts
     * - -i: interactive mode, sources ~/.bashrc
     */
    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"--login";
    child_argv[2] = (gchar *)"-i";
    child_argv[3] = (gchar *)"-c";
    child_argv[4] = (gchar *)"alias -p";
    child_argv[5] = NULL;

    flags = G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN |
            G_SPAWN_STDERR_TO_DEV_NULL;

    if (!g_spawn_sync(NULL, child_argv, NULL, flags,
                      NULL, NULL, &output, NULL, &status, NULL))
    {
        return;
    }

    if (output == NULL)
        return;

    /* Parse lines: "alias name='value'" */
    lines = g_strsplit(output, "\n", -1);
    g_free(output);

    for (iter = lines; *iter != NULL; iter++)
    {
        const gchar *line = *iter;
        const gchar *eq;
        gchar *name;
        gchar *value;

        if (!g_str_has_prefix(line, "alias "))
            continue;

        line += 6;  /* skip "alias " */
        eq = strchr(line, '=');
        if (eq == NULL)
            continue;

        name = g_strndup(line, (gsize)(eq - line));

        /* Unquote the value using shell rules.
         * bash's "alias -p" escapes embedded single quotes as '\''
         * (close-quote, backslash-literal, open-quote), so simple
         * outer-quote stripping is insufficient.  g_shell_unquote
         * handles all concatenated single/double/escape segments. */
        {
            GError *qerr = NULL;

            value = g_shell_unquote(eq + 1, &qerr);
            if (value == NULL) {
                /* Fallback: use raw value if unquoting fails */
                g_clear_error(&qerr);
                value = g_strdup(eq + 1);
            }
        }

        bacon_shell_set_alias(shell, name, value);
        g_free(name);
        g_free(value);
    }

    g_strfreev(lines);
}

/* --- GDB launch mode --- */

static gint
run_gdb_mode(const gchar *script_path)
{
    gchar *tmp_binary;
    gchar *compile_cmd;
    gint compile_status = 0;

    if (!g_file_test(script_path, G_FILE_TEST_IS_REGULAR)) {
        g_printerr("bacon: --gdb: %s: No such file\n", script_path);
        return 1;
    }

    tmp_binary = g_strdup_printf("/tmp/bacon-gdb-%u",
                                 g_str_hash(script_path));

    compile_cmd = g_strdup_printf(
        "gcc -std=gnu89 -g -O0 -o %s %s "
        "$(pkg-config --cflags --libs glib-2.0 gio-2.0) 2>&1",
        tmp_binary, script_path);

    {
        gchar *child_argv[4];

        child_argv[0] = (gchar *)"/bin/sh";
        child_argv[1] = (gchar *)"-c";
        child_argv[2] = compile_cmd;
        child_argv[3] = NULL;

        if (!g_spawn_sync(NULL, child_argv, NULL,
                          G_SPAWN_SEARCH_PATH,
                          NULL, NULL,
                          NULL, NULL,
                          &compile_status, NULL)) {
            g_printerr("bacon: --gdb: compilation failed\n");
            g_free(compile_cmd);
            g_free(tmp_binary);
            return 1;
        }
    }

    g_free(compile_cmd);

    if (compile_status != 0) {
        g_printerr("bacon: --gdb: compilation failed (exit %d)\n",
                    compile_status);
        g_free(tmp_binary);
        return 1;
    }

    /* Launch gdb with the compiled binary */
    g_print("Launching gdb with %s...\n", tmp_binary);
    execlp("gdb", "gdb", tmp_binary, (char *)NULL);

    /* execlp only returns on error */
    g_printerr("bacon: --gdb: failed to exec gdb: %s\n",
               g_strerror(errno));
    g_free(tmp_binary);
    return 1;
}

/* --- Generate C source (--generate-c) --- */

/**
 * resolve_function_path:
 * @name: function name or file path
 *
 * Searches for a crispy C source file matching @name.  Search order:
 *  1. If @name is an existing file path, use it directly
 *  2. @name with ".c" appended if it lacks an extension
 *  3. Each function directory: dir/@name, dir/@name.c
 *
 * Returns: (transfer full) (nullable): resolved path, or %NULL
 */
static gchar *
resolve_function_path(const gchar *name)
{
    const gchar *home;
    gchar *path;

    /* 1. Direct path */
    if (g_file_test(name, G_FILE_TEST_IS_REGULAR))
        return g_strdup(name);

    /* 2. Append .c if no extension */
    if (strchr(name, '.') == NULL) {
        path = g_strdup_printf("%s.c", name);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
            return path;
        g_free(path);
    }

    /* 3. Search ~/.bacon/functions/ */
    home = g_get_home_dir();

    path = g_build_filename(home, ".bacon", "functions", name, NULL);
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
        return path;
    g_free(path);

    /* Try with .c */
    if (strchr(name, '.') == NULL) {
        gchar *name_c;

        name_c = g_strdup_printf("%s.c", name);
        path = g_build_filename(home, ".bacon", "functions", name_c, NULL);
        g_free(name_c);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
            return path;
        g_free(path);
    }

    /* 4. Search XDG config dir */
    path = g_build_filename(g_get_user_config_dir(),
                             "bacon", "functions", name, NULL);
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
        return path;
    g_free(path);

    if (strchr(name, '.') == NULL) {
        gchar *name_c;

        name_c = g_strdup_printf("%s.c", name);
        path = g_build_filename(g_get_user_config_dir(),
                                 "bacon", "functions", name_c, NULL);
        g_free(name_c);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
            return path;
        g_free(path);
    }

    return NULL;
}

/**
 * file_has_main:
 * @contents: file contents to scan
 *
 * Simple heuristic: returns %TRUE if the file contains a main()
 * function definition (standalone program, not a bacon function).
 */
static gboolean
file_has_main(const gchar *contents)
{
    const gchar *p;

    p = contents;
    while ((p = strstr(p, "main")) != NULL) {
        const gchar *before;
        const gchar *after;

        /* Check it's not part of a larger identifier */
        before = (p > contents) ? p - 1 : NULL;
        if (before != NULL && (g_ascii_isalnum(*before) || *before == '_')) {
            p += 4;
            continue;
        }

        after = p + 4;
        while (*after == ' ' || *after == '\t')
            after++;

        if (*after == '(') {
            return TRUE;
        }

        p += 4;
    }

    return FALSE;
}

static gint
run_generate_c(const gchar *name)
{
    gchar *path;
    gchar *contents;
    GError *err = NULL;

    path = resolve_function_path(name);
    if (path == NULL) {
        g_printerr("bacon: --generate-c: cannot find '%s'\n", name);
        g_printerr("Searched: current directory, ~/.bacon/functions/\n");
        return 1;
    }

    if (!g_file_get_contents(path, &contents, NULL, &err)) {
        g_printerr("bacon: --generate-c: %s: %s\n", path, err->message);
        g_error_free(err);
        g_free(path);
        return 1;
    }

    /*
     * If the file already has a main(), it's a standalone program —
     * print as-is with a comment showing the source path.
     */
    if (file_has_main(contents)) {
        g_print("/* Source: %s (standalone — no wrapping needed) */\n\n",
                path);
        g_print("%s", contents);
    } else {
        gchar *generated;

        generated = bacon_shell_generate_c_source(contents);
        g_print("/* Generated from: %s */\n\n", path);
        g_print("%s", generated);
        g_free(generated);
    }

    g_free(contents);
    g_free(path);

    return 0;
}

/* --- Dump tokens (debugging) --- */

static void
dump_tokens(BaconShell *shell, const gchar *line)
{
    BaconParser *parser;
    GPtrArray *tokens;
    guint i;

    parser = g_object_new(BACON_TYPE_PARSER, NULL);
    tokens = bacon_parser_tokenize(parser, line);

    g_print("Tokenizing: \"%s\"\n", line);

    if (tokens != NULL) {
        for (i = 0; i < tokens->len; i++) {
            BaconToken *tok;

            tok = g_ptr_array_index(tokens, i);
            g_print("  [%u] type=%d \"%s\"\n", i, tok->type, tok->text);
        }
        g_ptr_array_unref(tokens);
    }

    g_object_unref(parser);
    (void)shell;
}

/* --- Dump AST (debugging) --- */

static const gchar *
pipeline_op_name(BaconPipelineOperator op)
{
    switch (op) {
    case BACON_PIPELINE_OP_NONE: return "NONE";
    case BACON_PIPELINE_OP_AND:  return "AND (&&)";
    case BACON_PIPELINE_OP_OR:   return "OR (||)";
    case BACON_PIPELINE_OP_SEQ:  return "SEQ (;)";
    default:                     return "UNKNOWN";
    }
}

static const gchar *
redir_mode_name(BaconRedirectionMode mode)
{
    switch (mode) {
    case BACON_REDIR_INPUT:      return "INPUT (<)";
    case BACON_REDIR_OUTPUT:     return "OUTPUT (>)";
    case BACON_REDIR_APPEND:     return "APPEND (>>)";
    case BACON_REDIR_ERR_OUTPUT: return "ERR_OUTPUT (2>)";
    case BACON_REDIR_ERR_APPEND: return "ERR_APPEND (2>>)";
    case BACON_REDIR_HEREDOC:    return "HEREDOC (<<)";
    case BACON_REDIR_HERESTRING: return "HERESTRING (<<<)";
    default:                     return "UNKNOWN";
    }
}

static void
dump_ast(BaconShell *shell, const gchar *line)
{
    BaconParser *parser;
    GPtrArray *pipelines;
    GError *error;
    guint pi;

    parser = bacon_parser_new(shell);
    error = NULL;
    pipelines = bacon_parser_parse(parser, line, &error);

    g_print("AST for: \"%s\"\n", line);

    if (pipelines == NULL) {
        if (error != NULL) {
            g_print("  Parse error: %s\n", error->message);
            g_error_free(error);
        } else {
            g_print("  (empty)\n");
        }
        g_object_unref(parser);
        return;
    }

    for (pi = 0; pi < pipelines->len; pi++) {
        BaconPipeline *pipeline;
        GPtrArray *stages;
        BaconPipelineOperator op;
        gboolean bg;
        guint si;

        pipeline = g_ptr_array_index(pipelines, pi);
        stages = bacon_pipeline_get_stages(pipeline);
        op = bacon_pipeline_get_operator(pipeline);
        bg = bacon_pipeline_get_background(pipeline);

        g_print("  Pipeline[%u]", pi);
        if (bg)
            g_print(" [background]");
        if (op != BACON_PIPELINE_OP_NONE)
            g_print(" -> %s", pipeline_op_name(op));
        g_print("\n");

        if (stages == NULL || stages->len == 0) {
            g_print("    (no stages)\n");
            continue;
        }

        for (si = 0; si < stages->len; si++) {
            BaconPipelineStage *stage;
            GPtrArray *argv;
            GPtrArray *redirs;
            guint ai;

            stage = g_ptr_array_index(stages, si);
            argv = bacon_pipeline_stage_get_argv(stage);
            redirs = bacon_pipeline_stage_get_redirections(stage);

            g_print("    Stage[%u]", si);
            if (si < stages->len - 1)
                g_print(" |");
            g_print("\n");

            /* argv */
            if (argv != NULL && argv->len > 0) {
                g_print("      argv:");
                for (ai = 0; ai < argv->len; ai++)
                    g_print(" \"%s\"", (const gchar *)g_ptr_array_index(argv, ai));
                g_print("\n");
            }

            /* redirections */
            if (redirs != NULL) {
                guint ri;

                for (ri = 0; ri < redirs->len; ri++) {
                    BaconRedirection *r;

                    r = g_ptr_array_index(redirs, ri);
                    g_print("      redir: fd=%d %s -> \"%s\"",
                            r->source_fd,
                            redir_mode_name(r->mode),
                            r->target);
                    if (r->clobber)
                        g_print(" [clobber]");
                    g_print("\n");
                }
            }
        }
    }

    g_ptr_array_unref(pipelines);
    g_object_unref(parser);
}

/* --- Print license --- */

static void
print_license(void)
{
    g_print(
        "bacon %s -- Bourne-Ascended C Orchestration in a Nutshell\n"
        "\n"
        "Copyright (C) 2026\n"
        "\n"
        "This program is free software: you can redistribute it and/or modify\n"
        "it under the terms of the GNU Affero General Public License as\n"
        "published by the Free Software Foundation, either version 3 of the\n"
        "License, or (at your option) any later version.\n"
        "\n"
        "This program is distributed in the hope that it will be useful,\n"
        "but WITHOUT ANY WARRANTY; without even the implied warranty of\n"
        "MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the\n"
        "GNU Affero General Public License for more details.\n"
        "\n"
        "You should have received a copy of the GNU Affero General Public\n"
        "License along with this program.  If not, see\n"
        "<https://www.gnu.org/licenses/>.\n",
        BACON_VERSION
    );
}

/* --- Main --- */

/* --- Merge $BACON_ARGS into argv --- */

/**
 * merge_bacon_args:
 * @argc: (inout): argument count
 * @argv: (inout): argument vector (NULL-terminated)
 * @merged_argv: (out): newly allocated merged vector (caller frees with g_strfreev)
 *
 * Reads $BACON_ARGS from the environment, parses it using shell quoting
 * rules, and appends the resulting words to the existing argv.  Updates
 * @argc and @argv to point to the merged array.  The caller must free
 * @merged_argv with g_strfreev() after option parsing is complete.
 *
 * Returns: %TRUE if a merge happened (caller must free merged_argv),
 *          %FALSE if $BACON_ARGS was absent/empty (nothing allocated).
 */
static gboolean
merge_bacon_args(int *argc, char ***argv, gchar ***merged_argv)
{
    const gchar *bacon_args;
    gchar **extra_argv = NULL;
    gint extra_argc = 0;
    GError *err = NULL;
    gchar **merged;
    gint i;
    gint total;

    bacon_args = g_getenv("BACON_ARGS");
    if (bacon_args == NULL || *bacon_args == '\0')
        return FALSE;

    if (!g_shell_parse_argv(bacon_args, &extra_argc, &extra_argv, &err)) {
        g_warning("bacon: failed to parse $BACON_ARGS: %s", err->message);
        g_error_free(err);
        return FALSE;
    }

    if (extra_argc == 0) {
        g_strfreev(extra_argv);
        return FALSE;
    }

    /* Build merged array: original argv + extra args + NULL */
    total = *argc + extra_argc;
    merged = g_new0(gchar *, (gsize)(total + 1));

    for (i = 0; i < *argc; i++)
        merged[i] = g_strdup((*argv)[i]);

    for (i = 0; i < extra_argc; i++)
        merged[*argc + i] = g_strdup(extra_argv[i]);

    merged[total] = NULL;
    g_strfreev(extra_argv);

    *argc = total;
    *argv = merged;
    *merged_argv = merged;
    return TRUE;
}

int
main(int argc, char **argv)
{
    GOptionContext *context;
    GError *error = NULL;
    gboolean is_login;
    gboolean is_interactive;
    guint flags = 0;
    BaconShell *shell;
    gint ret = 0;
    gchar **merged_argv = NULL;

    /* Merge $BACON_ARGS into argv before option parsing.
     * This allows setting custom parameters when bacon is invoked
     * via $SHELL (e.g. by terminal emulators, tmux, etc.) */
    merge_bacon_args(&argc, &argv, &merged_argv);

    context = g_option_context_new("[SCRIPT [ARGS...]]");
    g_option_context_set_summary(context,
        "bacon -- Bourne-Ascended C Orchestration in a Nutshell: a modular, GObject-based login shell");
    g_option_context_add_main_entries(context, option_entries, NULL);

    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_printerr("bacon: %s\n", error->message);
        g_printerr("Try 'bacon --help' for more information.\n");
        g_error_free(error);
        g_option_context_free(context);
        return 2;
    }

    g_option_context_free(context);

    /* Handle --version */
    if (opt_version) {
        g_print("bacon %s\n", BACON_VERSION);
        return 0;
    }

    /* Handle --license */
    if (opt_license) {
        print_license();
        return 0;
    }

    /* Handle --gdb */
    if (opt_gdb_script != NULL) {
        ret = run_gdb_mode(opt_gdb_script);
        g_free(opt_gdb_script);
        return ret;
    }

    /* Handle --generate-c NAME */
    if (opt_generate_c != NULL) {
        ret = run_generate_c(opt_generate_c);
        g_free(opt_generate_c);
        return ret;
    }

    /* Detect mode */
    is_login = opt_login || is_login_shell(argv[0]);
    is_interactive = opt_interactive || (isatty(STDIN_FILENO) && argc <= 1 &&
                                         opt_command == NULL);

    /* Build flags */
    if (is_login)
        flags |= BACON_FLAG_LOGIN;
    if (is_interactive)
        flags |= BACON_FLAG_INTERACTIVE;
    if (opt_posix)
        flags |= BACON_FLAG_POSIX;
    if (opt_xtrace)
        flags |= BACON_FLAG_XTRACE;
    if (opt_errexit)
        flags |= BACON_FLAG_ERREXIT;
    if (opt_nounset)
        flags |= BACON_FLAG_NOUNSET;

    /* Handle -o option */
    if (opt_set_option != NULL) {
        if (g_strcmp0(opt_set_option, "pipefail") == 0)
            flags |= BACON_FLAG_PIPEFAIL;
        g_free(opt_set_option);
    }

    /* Set up signals for interactive mode */
    if (is_interactive) {
        setup_signals();
    }

    /* Create the shell with all builtins and modules */
    shell = create_shell(flags);

    /* Dispatch startup hooks early so module-provided builtins are
     * available in all modes (interactive, -c, scripts, piped stdin).
     * For interactive mode, bacon_shell_run() dispatches again after
     * readline init — this is safe because register_builtin uses
     * g_hash_table_replace (idempotent). */
    {
        BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
        if (mm != NULL)
            bacon_module_manager_dispatch_startup(mm, shell);
    }

    /* Handle --dump-tokens */
    if (opt_dump_tokens != NULL) {
        dump_tokens(shell, opt_dump_tokens);
        g_free(opt_dump_tokens);
        g_object_unref(shell);
        return 0;
    }

    /* Handle --dump-ast */
    if (opt_dump_ast != NULL) {
        dump_ast(shell, opt_dump_ast);
        g_free(opt_dump_ast);
        g_object_unref(shell);
        return 0;
    }

    /* Source RC files (unless --norc) */
    if (!opt_norc) {
        if (is_login) {
            source_login_rc_files(shell);
        } else if (is_interactive) {
            source_interactive_rc_files(shell);
        } else {
            source_noninteractive_rc_files(shell);
        }

        /* Import bash aliases if source_bashrc=true in config */
        if (is_interactive || is_login)
            import_bashrc_aliases(shell);
    }

    /* Handle -c command */
    if (opt_command != NULL) {
        ret = bacon_shell_execute_line(shell, opt_command);
        g_free(opt_command);
        g_object_unref(shell);
        return ret;
    }

    /* Handle script file argument */
    if (argc > 1) {
        GError *err = NULL;

        if (!bacon_shell_source_file(shell, argv[1], &err)) {
            g_printerr("bacon: %s: %s\n", argv[1], err->message);
            g_error_free(err);
            ret = 127;
        } else {
            ret = bacon_shell_get_last_exit_code(shell);
        }
        g_object_unref(shell);
        return ret;
    }

    /* Piped stdin: read and execute as script */
    if (!isatty(STDIN_FILENO)) {
        GString *buf;
        gchar **lines;
        gchar chunk[4096];
        gsize n;

        buf = g_string_new(NULL);
        while ((n = fread(chunk, 1, sizeof(chunk), stdin)) > 0)
            g_string_append_len(buf, chunk, (gssize)n);

        lines = g_strsplit(buf->str, "\n", -1);
        g_string_free(buf, TRUE);

        bacon_shell_execute_lines(shell, lines);

        g_strfreev(lines);
        ret = bacon_shell_get_last_exit_code(shell);
        g_object_unref(shell);
        return ret;
    }

    /* Interactive REPL */
    if (opt_banner)
        g_print("bacon %s -- Bourne-Ascended C Orchestration in a Nutshell\n", BACON_VERSION);
    bacon_shell_run(shell);

    ret = bacon_shell_get_last_exit_code(shell);
    g_object_unref(shell);

    return ret;
}

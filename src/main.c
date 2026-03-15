/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - crsh entry point */

#define CRSH_COMPILATION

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

#include "crsh-types.h"

/*
 * Forward declarations - the full headers pull in types that
 * may not all exist yet.  We reference these by GType and
 * construct them indirectly where possible.
 */

/* Version info */
#ifndef CRSH_VERSION
#define CRSH_VERSION "0.1.0"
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
static gboolean opt_generate_c    = FALSE;
static gchar   *opt_dump_tokens   = NULL;
static gchar   *opt_dump_ast      = NULL;
static gchar   *opt_module_dir    = NULL;
static gboolean opt_version       = FALSE;
static gboolean opt_license       = FALSE;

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
        "generate-c", 0, 0, G_OPTION_ARG_NONE, &opt_generate_c,
        "Generate intermediate C code and print it", NULL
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
        "module-dir", 0, 0, G_OPTION_ARG_STRING, &opt_module_dir,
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

    /* Reap zombie children */
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;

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

/* --- RC file sourcing --- */

static void
source_file_if_exists(const gchar *path)
{
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        gchar *child_argv[4];
        gint exit_status = 0;

        child_argv[0] = (gchar *)"/bin/sh";
        child_argv[1] = (gchar *)"-c";
        child_argv[2] = g_strdup_printf(". '%s'", path);
        child_argv[3] = NULL;

        g_spawn_sync(NULL, child_argv, NULL,
                     G_SPAWN_SEARCH_PATH,
                     NULL, NULL,
                     NULL, NULL,
                     &exit_status, NULL);

        g_free(child_argv[2]);
    }
}

static void
source_login_rc_files(void)
{
    const gchar *home;
    gchar *path;

    /* System-wide profile */
    source_file_if_exists("/etc/profile");

    home = g_getenv("HOME");
    if (home == NULL)
        home = g_get_home_dir();

    /* User profile: ~/.crsh_profile takes priority over ~/.profile */
    path = g_build_filename(home, ".crsh_profile", NULL);
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        source_file_if_exists(path);
    } else {
        gchar *profile;

        profile = g_build_filename(home, ".profile", NULL);
        source_file_if_exists(profile);
        g_free(profile);
    }
    g_free(path);

    /* Always source ~/.crshrc for login shells too */
    path = g_build_filename(home, ".crshrc", NULL);
    source_file_if_exists(path);
    g_free(path);
}

static void
source_interactive_rc_files(void)
{
    const gchar *home;
    gchar *path;

    home = g_getenv("HOME");
    if (home == NULL)
        home = g_get_home_dir();

    path = g_build_filename(home, ".crshrc", NULL);
    source_file_if_exists(path);
    g_free(path);
}

static void
source_noninteractive_rc_files(void)
{
    const gchar *crsh_env;

    crsh_env = g_getenv("CRSH_ENV");
    if (crsh_env != NULL) {
        source_file_if_exists(crsh_env);
    }
}

/* --- REPL (simple readline-based loop) --- */

static gint
run_repl(void)
{
    gchar buf[4096];
    gint last_status = 0;

    g_print("crsh %s -- Crispy Shell\n", CRSH_VERSION);

    while (TRUE) {
        gchar *line;
        gchar *child_argv[4];
        gint exit_status = 0;

        /* Print prompt */
        g_print("crsh> ");
        fflush(stdout);

        sigint_received = 0;

        line = fgets(buf, (int)sizeof(buf), stdin);
        if (line == NULL) {
            /* EOF */
            g_print("\nexit\n");
            break;
        }

        /* Strip trailing newline */
        g_strstrip(line);

        if (line[0] == '\0')
            continue;

        /* Check for exit */
        if (g_str_has_prefix(line, "exit")) {
            gchar *arg;
            gint code = 0;

            arg = line + 4;
            while (*arg == ' ')
                arg++;

            if (*arg != '\0') {
                code = (gint)strtol(arg, NULL, 10);
            }
            return code;
        }

        /*
         * Execute via bash for now.  Once the full shell
         * infrastructure (parser, pipeline, etc.) is connected,
         * this will be replaced with CrshShell's eval path.
         */
        child_argv[0] = (gchar *)"bash";
        child_argv[1] = (gchar *)"-c";
        child_argv[2] = line;
        child_argv[3] = NULL;

        if (g_spawn_sync(NULL, child_argv, NULL,
                         G_SPAWN_SEARCH_PATH |
                         G_SPAWN_CHILD_INHERITS_STDIN,
                         NULL, NULL,
                         NULL, NULL,
                         &exit_status, NULL)) {
            if (WIFEXITED(exit_status))
                last_status = WEXITSTATUS(exit_status);
            else
                last_status = exit_status;
        } else {
            last_status = 127;
        }

        (void)last_status;
    }

    return 0;
}

/* --- Execute -c command --- */

static gint
run_command_string(const gchar *command)
{
    gchar *child_argv[4];
    gint exit_status = 0;

    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"-c";
    child_argv[2] = (gchar *)command;
    child_argv[3] = NULL;

    if (!g_spawn_sync(NULL, child_argv, NULL,
                      G_SPAWN_SEARCH_PATH |
                      G_SPAWN_CHILD_INHERITS_STDIN,
                      NULL, NULL,
                      NULL, NULL,
                      &exit_status, NULL)) {
        return 127;
    }

    if (WIFEXITED(exit_status))
        return WEXITSTATUS(exit_status);

    return exit_status;
}

/* --- Execute script file --- */

static gint
run_script_file(const gchar *filename)
{
    gchar *contents;
    gsize length;
    GError *error = NULL;
    gint ret;

    if (!g_file_get_contents(filename, &contents, &length, &error)) {
        g_printerr("crsh: %s: %s\n", filename, error->message);
        g_error_free(error);
        return 127;
    }

    ret = run_command_string(contents);
    g_free(contents);
    return ret;
}

/* --- GDB launch mode --- */

static gint
run_gdb_mode(const gchar *script_path)
{
    gchar *tmp_binary;
    gchar *compile_cmd;
    gint compile_status = 0;

    if (!g_file_test(script_path, G_FILE_TEST_IS_REGULAR)) {
        g_printerr("crsh: --gdb: %s: No such file\n", script_path);
        return 1;
    }

    tmp_binary = g_strdup_printf("/tmp/crsh-gdb-%u",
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
            g_printerr("crsh: --gdb: compilation failed\n");
            g_free(compile_cmd);
            g_free(tmp_binary);
            return 1;
        }
    }

    g_free(compile_cmd);

    if (compile_status != 0) {
        g_printerr("crsh: --gdb: compilation failed (exit %d)\n",
                    compile_status);
        g_free(tmp_binary);
        return 1;
    }

    /* Launch gdb with the compiled binary */
    g_print("Launching gdb with %s...\n", tmp_binary);
    execlp("gdb", "gdb", tmp_binary, (char *)NULL);

    /* execlp only returns on error */
    g_printerr("crsh: --gdb: failed to exec gdb: %s\n",
               g_strerror(errno));
    g_free(tmp_binary);
    return 1;
}

/* --- Dump tokens (debugging) --- */

static void
dump_tokens(const gchar *line)
{
    /*
     * A full implementation would use CrshParser to tokenize
     * the line.  For now, we do simple whitespace splitting
     * to demonstrate the interface.
     */
    gchar **tokens;
    gchar **p;
    gint i;

    g_print("Tokenizing: \"%s\"\n", line);

    tokens = g_strsplit_set(line, " \t", -1);

    i = 0;
    for (p = tokens; *p != NULL; p++) {
        if ((*p)[0] == '\0')
            continue;
        g_print("  [%d] WORD \"%s\"\n", i, *p);
        i++;
    }

    g_strfreev(tokens);
}

/* --- Dump AST (debugging) --- */

static void
dump_ast(const gchar *line)
{
    /*
     * A full implementation would use CrshParser to parse and
     * produce an AST.  For now, just show we received the line.
     */
    g_print("Parsing: \"%s\"\n", line);
    g_print("  (AST dump not yet implemented - requires CrshParser)\n");
}

/* --- Print license --- */

static void
print_license(void)
{
    g_print(
        "crsh %s -- Crispy Shell\n"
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
        CRSH_VERSION
    );
}

/* --- Main --- */

int
main(int argc, char **argv)
{
    GOptionContext *context;
    GError *error = NULL;
    gboolean is_login;
    gboolean is_interactive;
    guint flags = 0;

    context = g_option_context_new("[SCRIPT [ARGS...]]");
    g_option_context_set_summary(context,
        "crsh -- Crispy Shell: a modular, GObject-based login shell");
    g_option_context_add_main_entries(context, option_entries, NULL);

    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_printerr("crsh: %s\n", error->message);
        g_printerr("Try 'crsh --help' for more information.\n");
        g_error_free(error);
        g_option_context_free(context);
        return 2;
    }

    g_option_context_free(context);

    /* Handle --version */
    if (opt_version) {
        g_print("crsh %s\n", CRSH_VERSION);
        return 0;
    }

    /* Handle --license */
    if (opt_license) {
        print_license();
        return 0;
    }

    /* Handle --dump-tokens */
    if (opt_dump_tokens != NULL) {
        dump_tokens(opt_dump_tokens);
        g_free(opt_dump_tokens);
        return 0;
    }

    /* Handle --dump-ast */
    if (opt_dump_ast != NULL) {
        dump_ast(opt_dump_ast);
        g_free(opt_dump_ast);
        return 0;
    }

    /* Handle --gdb */
    if (opt_gdb_script != NULL) {
        gint ret;

        ret = run_gdb_mode(opt_gdb_script);
        g_free(opt_gdb_script);
        return ret;
    }

    /* Handle --generate-c */
    if (opt_generate_c) {
        g_print("/* --generate-c: code generation not yet implemented */\n");
        return 0;
    }

    /* Detect mode */
    is_login = opt_login || is_login_shell(argv[0]);
    is_interactive = opt_interactive || (isatty(STDIN_FILENO) && argc <= 1 &&
                                         opt_command == NULL);

    /* Build flags */
    if (is_login)
        flags |= CRSH_FLAG_LOGIN;
    if (is_interactive)
        flags |= CRSH_FLAG_INTERACTIVE;
    if (opt_posix)
        flags |= CRSH_FLAG_POSIX;
    if (opt_xtrace)
        flags |= CRSH_FLAG_XTRACE;
    if (opt_errexit)
        flags |= CRSH_FLAG_ERREXIT;
    if (opt_nounset)
        flags |= CRSH_FLAG_NOUNSET;

    /* Handle -o option */
    if (opt_set_option != NULL) {
        if (g_strcmp0(opt_set_option, "pipefail") == 0)
            flags |= CRSH_FLAG_PIPEFAIL;
        g_free(opt_set_option);
    }

    /* Set up signals for interactive mode */
    if (is_interactive) {
        setup_signals();
    }

    /* Source RC files (unless --norc) */
    if (!opt_norc) {
        if (is_login) {
            source_login_rc_files();
        } else if (is_interactive) {
            source_interactive_rc_files();
        } else {
            source_noninteractive_rc_files();
        }
    }

    /* Handle -c command */
    if (opt_command != NULL) {
        gint ret;

        ret = run_command_string(opt_command);
        g_free(opt_command);
        return ret;
    }

    /* Handle script file argument */
    if (argc > 1) {
        return run_script_file(argv[1]);
    }

    /* Interactive REPL */
    return run_repl();
}

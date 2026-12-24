/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define _GNU_SOURCE
#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-job-manager.h"

typedef struct {
    BaconFlags flags;
    gboolean ignore_ttou;
    gboolean source;
    gboolean pipeline;
    gboolean background;
    gboolean foreground;
} TerminalCase;

static gchar *test_binary;

/* Run as an external pipeline stage and inspect the actual kernel state. */
static gint
probe_terminal(const gchar *mode, const gchar *host_group)
{
    pid_t host;
    pid_t group;
    pid_t foreground;
    gint tty;

    host = (pid_t)g_ascii_strtoll(host_group, NULL, 10);
    group = getpgrp();
    tty = open("/dev/tty", O_RDONLY);
    if (tty < 0)
        return 10;
    foreground = tcgetpgrp(tty);
    close(tty);

    if (strcmp(mode, "job") == 0)
        return group != host && foreground == group ? 0 : 11;
    /* One program is the job itself, as in bash, and leads its group. */
    if (strcmp(mode, "background") == 0)
        return group == getpid() && group != host && foreground == host ? 0 : 12;
    return group == host && foreground == host ? 0 : 13;
}

static void
exercise_shell(const TerminalCase *test)
{
    g_autoptr(BaconShell) shell = bacon_shell_new(test->flags);
    g_autofree gchar *quoted = g_shell_quote(test_binary);
    g_autofree gchar *command = NULL;
    const gchar *mode;
    struct sigaction before;
    struct sigaction after;
    pid_t host;
    gint result;

    host = getpgrp();
    bacon_shell_register_default_builtins(shell);
    g_assert_cmpint(sigaction(SIGTTOU, NULL, &before), ==, 0);
    mode = test->background ? "background"
         : test->ignore_ttou && (test->flags & BACON_FLAG_INTERACTIVE)
         ? "job" : "inherit";
    command = g_strdup_printf("%s%s --terminal-probe %s %ld%s",
                              test->pipeline ? "/bin/sleep 0.1 | " : "",
                              quoted, mode, (long)host,
                              test->background ? " &" : "");

    if (test->foreground) {
        BaconJobManager *manager;
        pid_t child;
        guint id;
        gint status;

        /* A stopped job is synchronized without timing assumptions. */
        child = fork();
        g_assert_cmpint(child, >=, 0);
        if (child == 0) {
            setpgid(0, 0);
            raise(SIGSTOP);
            _exit(0);
        }
        g_assert_cmpint(setpgid(child, child), ==, 0);
        g_assert_cmpint(waitpid(child, &status, WUNTRACED), ==, child);
        g_assert_true(WIFSTOPPED(status));
        manager = bacon_shell_get_job_manager(shell);
        id = bacon_job_manager_add_job(manager, child, "terminal test");
        /* Resume independently: add_job initially marks the job running. */
        kill(-child, SIGCONT);
        bacon_job_manager_foreground(manager, id);
    } else if (test->source) {
        g_autofree gchar *path = NULL;
        g_autoptr(GError) error = NULL;
        gint fd;

        fd = g_file_open_tmp("bacon-terminal-XXXXXX", &path, &error);
        g_assert_no_error(error);
        g_assert_cmpint(fd, >=, 0);
        close(fd);
        g_assert_true(g_file_set_contents(path, command, -1, &error));
        g_assert_no_error(error);
        result = bacon_shell_source_file(shell, path, &error);
        g_unlink(path);
        g_assert_no_error(error);
        g_assert_true(result);
        g_assert_cmpint(bacon_shell_get_last_exit_code(shell), ==, 0);
    } else {
        result = bacon_shell_execute_line(shell, command);
        g_assert_cmpint(result, ==, 0);
        if (test->background)
            g_assert_cmpint(bacon_shell_execute_line(shell, "wait"), ==, 0);
    }

    g_assert_cmpint(tcgetpgrp(STDIN_FILENO), ==, host);
    g_assert_cmpint(sigaction(SIGTTOU, NULL, &after), ==, 0);
    g_assert_true(before.sa_handler == after.sa_handler);
}

static void
test_terminal_control(gconstpointer data)
{
    const TerminalCase *test = data;

    if (g_test_subprocess()) {
        gint master;
        gint slave;
        gint gate[2];
        gint status;
        pid_t worker;
        gchar ready;

        /* Own a private terminal. The supervisor stays in a different
         * group, so the worker's group is not orphaned and SIGTTOU really
         * stops it. Never attach the test runner's terminal. */
        g_assert_cmpint(setsid(), >, 0);
        master = posix_openpt(O_RDWR | O_NOCTTY);
        g_assert_cmpint(master, >=, 0);
        g_assert_cmpint(grantpt(master), ==, 0);
        g_assert_cmpint(unlockpt(master), ==, 0);
        slave = open(ptsname(master), O_RDWR | O_NOCTTY);
        g_assert_cmpint(slave, >=, 0);
        g_assert_cmpint(ioctl(slave, TIOCSCTTY, 0), ==, 0);
        g_assert_cmpint(pipe(gate), ==, 0);
        signal(SIGTTOU, SIG_IGN);
        signal(SIGHUP, SIG_IGN);

        worker = fork();
        g_assert_cmpint(worker, >=, 0);
        if (worker == 0) {
            close(master);
            close(gate[1]);
            g_assert_cmpint(setpgid(0, 0), ==, 0);
            g_assert_cmpint(dup2(slave, STDIN_FILENO), ==, STDIN_FILENO);
            close(slave);
            signal(SIGTTOU, test->ignore_ttou ? SIG_IGN : SIG_DFL);
            signal(SIGTTIN, SIG_DFL);
            g_assert_cmpint(read(gate[0], &ready, 1), ==, 1);
            close(gate[0]);
            exercise_shell(test);
            _exit(0);
        }

        close(gate[0]);
        g_assert_cmpint(setpgid(worker, worker), ==, 0);
        g_assert_cmpint(tcsetpgrp(slave, worker), ==, 0);
        g_assert_cmpint(write(gate[1], "x", 1), ==, 1);
        close(gate[1]);
        g_assert_cmpint(waitpid(worker, &status, WUNTRACED), ==, worker);
        if (WIFSTOPPED(status)) {
            g_printerr("embedded shell stopped by signal %d\n", WSTOPSIG(status));
            kill(-worker, SIGKILL);
            waitpid(worker, NULL, 0);
        }
        close(slave);
        close(master);
        g_assert_true(WIFEXITED(status));
        g_assert_cmpint(WEXITSTATUS(status), ==, 0);
        return;
    }

    g_test_trap_subprocess(NULL, 5 * G_USEC_PER_SEC, 0);
    g_test_trap_assert_passed();
}

int
main(int argc, char **argv)
{
    static const TerminalCase embedded = { BACON_FLAG_INTERACTIVE, FALSE, FALSE, FALSE, FALSE, FALSE };
    static const TerminalCase source = { BACON_FLAG_INTERACTIVE, FALSE, TRUE, FALSE, FALSE, FALSE };
    static const TerminalCase pipeline = { BACON_FLAG_INTERACTIVE, FALSE, FALSE, TRUE, FALSE, FALSE };
    static const TerminalCase batch = { BACON_FLAG_NONE, TRUE, FALSE, FALSE, FALSE, FALSE };
    static const TerminalCase interactive = { BACON_FLAG_INTERACTIVE, TRUE, FALSE, FALSE, FALSE, FALSE };
    static const TerminalCase interactive_pipeline = { BACON_FLAG_INTERACTIVE, TRUE, FALSE, TRUE, FALSE, FALSE };
    static const TerminalCase background = { BACON_FLAG_INTERACTIVE, TRUE, FALSE, FALSE, TRUE, FALSE };
    static const TerminalCase foreground = { BACON_FLAG_INTERACTIVE, FALSE, FALSE, FALSE, FALSE, TRUE };
    gint result;

    if (argc == 4 && strcmp(argv[1], "--terminal-probe") == 0)
        return probe_terminal(argv[2], argv[3]);

    test_binary = g_canonicalize_filename(argv[0], NULL);
    g_test_init(&argc, &argv, NULL);
    g_test_add_data_func("/terminal/embedded-command", &embedded, test_terminal_control);
    g_test_add_data_func("/terminal/embedded-source", &source, test_terminal_control);
    g_test_add_data_func("/terminal/embedded-pipeline", &pipeline, test_terminal_control);
    g_test_add_data_func("/terminal/batch", &batch, test_terminal_control);
    g_test_add_data_func("/terminal/interactive-command", &interactive, test_terminal_control);
    g_test_add_data_func("/terminal/interactive-pipeline", &interactive_pipeline, test_terminal_control);
    g_test_add_data_func("/terminal/background", &background, test_terminal_control);
    g_test_add_data_func("/terminal/embedded-fg", &foreground, test_terminal_control);
    result = g_test_run();
    g_free(test_binary);
    return result;
}

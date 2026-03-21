/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline.c - Pipeline execution chain implementation */

#define BACON_COMPILATION
#include "bacon-pipeline.h"
#include "bacon-pipeline-stage.h"
#include "bacon-environment.h"
#include "bacon-io-context.h"
#include "bacon-shell.h"
#include "bacon-job-manager.h"
#include "../interfaces/bacon-executable.h"
#include "../commands/bacon-command.h"
#include "../executables/bacon-external-command.h"
#include "../boxed/bacon-redirection.h"
#include "../boxed/bacon-pipeline-result.h"
#include "../bacon-types.h"

#include <gio/gio.h>
#include <gio/gunixinputstream.h>
#include <gio/gunixoutputstream.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <termios.h>

/**
 * SECTION:bacon-pipeline
 * @title: BaconPipeline
 * @short_description: Pipeline execution chain
 *
 * #BaconPipeline represents a chain of commands connected by pipes
 * (e.g. "ls -l | grep foo | wc -l").  Each stage is a
 * #BaconPipelineStage.  Execution creates pipe pairs between stages,
 * forks external commands, and calls builtins in-process.
 */

typedef struct _BaconPipelinePrivate BaconPipelinePrivate;

struct _BaconPipelinePrivate
{
    GPtrArray            *stages;       /* (element-type BaconPipelineStage) */
    gboolean              background;
    gboolean              negate;        /* ! prefix — invert exit code */
    BaconPipelineOperator  op;
    BaconPipelineResult   *result;       /* cached result from last execute */
};

struct _BaconPipeline
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconPipeline, bacon_pipeline, G_TYPE_OBJECT)

static void
bacon_pipeline_dispose(GObject *object)
{
    BaconPipelinePrivate *priv;

    priv = bacon_pipeline_get_instance_private(BACON_PIPELINE(object));

    g_ptr_array_set_size(priv->stages, 0);

    G_OBJECT_CLASS(bacon_pipeline_parent_class)->dispose(object);
}

static void
bacon_pipeline_finalize(GObject *object)
{
    BaconPipelinePrivate *priv;

    priv = bacon_pipeline_get_instance_private(BACON_PIPELINE(object));

    g_ptr_array_unref(priv->stages);

    if (priv->result != NULL)
        bacon_pipeline_result_free(priv->result);

    G_OBJECT_CLASS(bacon_pipeline_parent_class)->finalize(object);
}

static void
bacon_pipeline_class_init(BaconPipelineClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = bacon_pipeline_dispose;
    object_class->finalize = bacon_pipeline_finalize;
}

static void
bacon_pipeline_init(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    priv = bacon_pipeline_get_instance_private(self);

    priv->stages = g_ptr_array_new_with_free_func(g_object_unref);
    priv->background = FALSE;
    priv->op = BACON_PIPELINE_OP_NONE;
    priv->result = NULL;
}

BaconPipeline *
bacon_pipeline_new(void)
{
    return g_object_new(BACON_TYPE_PIPELINE, NULL);
}

void
bacon_pipeline_add_stage(BaconPipeline      *self,
                         BaconPipelineStage *stage)
{
    BaconPipelinePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE(self));
    g_return_if_fail(BACON_IS_PIPELINE_STAGE(stage));

    priv = bacon_pipeline_get_instance_private(self);

    g_ptr_array_add(priv->stages, g_object_ref(stage));
}

GPtrArray *
bacon_pipeline_get_stages(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), NULL);

    priv = bacon_pipeline_get_instance_private(self);

    return priv->stages;
}

gboolean
bacon_pipeline_get_background(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), FALSE);

    priv = bacon_pipeline_get_instance_private(self);

    return priv->background;
}

void
bacon_pipeline_set_background(BaconPipeline *self,
                              gboolean      background)
{
    BaconPipelinePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE(self));

    priv = bacon_pipeline_get_instance_private(self);

    priv->background = background;
}

gboolean
bacon_pipeline_get_negate(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), FALSE);

    priv = bacon_pipeline_get_instance_private(self);

    return priv->negate;
}

void
bacon_pipeline_set_negate(BaconPipeline *self,
                           gboolean      negate)
{
    BaconPipelinePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE(self));

    priv = bacon_pipeline_get_instance_private(self);

    priv->negate = negate;
}

BaconPipelineOperator
bacon_pipeline_get_operator(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), BACON_PIPELINE_OP_NONE);

    priv = bacon_pipeline_get_instance_private(self);

    return priv->op;
}

void
bacon_pipeline_set_operator(BaconPipeline         *self,
                            BaconPipelineOperator  op)
{
    BaconPipelinePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE(self));

    priv = bacon_pipeline_get_instance_private(self);

    priv->op = op;
}

/**
 * apply_redirections_child:
 * @stage: the pipeline stage
 *
 * Applies I/O redirections in a forked child process by opening
 * files and dup2-ing file descriptors.
 *
 * Returns: %TRUE on success, %FALSE on failure
 */
static gboolean
apply_redirections_child(BaconPipelineStage *stage)
{
    GPtrArray *redirs;
    guint i;
    int fd;
    int flags;

    redirs = bacon_pipeline_stage_get_redirections(stage);

    for (i = 0; i < redirs->len; i++) {
        BaconRedirection *redir;

        redir = g_ptr_array_index(redirs, i);

        switch (redir->mode) {
        case BACON_REDIR_INPUT:
            fd = open(redir->target, O_RDONLY);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case BACON_REDIR_OUTPUT:
            flags = O_WRONLY | O_CREAT;
            if (redir->clobber)
                flags |= O_TRUNC;
            else
                flags |= O_EXCL;  /* noclobber: fail if file exists */
            fd = open(redir->target, flags, 0644);
            if (fd < 0 && !redir->clobber && errno == EEXIST) {
                g_printerr("bash: %s: cannot overwrite existing file\n",
                            redir->target);
                return FALSE;
            }
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case BACON_REDIR_APPEND:
            fd = open(redir->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case BACON_REDIR_ERR_OUTPUT:
            /* Handle fd-to-fd redirect: 2>&1 */
            if (redir->target[0] == '&' && g_ascii_isdigit(redir->target[1])) {
                int dest_fd;

                dest_fd = (int)strtol(redir->target + 1, NULL, 10);
                if (dup2(dest_fd, redir->source_fd) < 0)
                    return FALSE;
            } else {
                fd = open(redir->target, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd < 0)
                    return FALSE;
                if (dup2(fd, redir->source_fd) < 0) {
                    close(fd);
                    return FALSE;
                }
                close(fd);
            }
            break;

        case BACON_REDIR_ERR_APPEND:
            fd = open(redir->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case BACON_REDIR_HEREDOC:
        case BACON_REDIR_HERESTRING:
            {
                int pipefd[2];

                if (pipe(pipefd) < 0)
                    return FALSE;

                /* Write the content into the pipe */
                {
                    gsize target_len;
                    gssize written;

                    target_len = strlen(redir->target);
                    written = write(pipefd[1], redir->target, target_len);
                    /* Here-strings get a trailing newline */
                    if (redir->mode == BACON_REDIR_HERESTRING)
                        written = write(pipefd[1], "\n", 1);
                    (void)written;
                }
                close(pipefd[1]);

                if (dup2(pipefd[0], redir->source_fd) < 0) {
                    close(pipefd[0]);
                    return FALSE;
                }
                close(pipefd[0]);
            }
            break;
        }
    }

    return TRUE;
}

/**
 * build_argv_strv:
 * @stage: a #BaconPipelineStage
 *
 * Constructs a NULL-terminated string array from the stage's argv
 * suitable for execvp().
 *
 * Returns: (transfer full): a newly-allocated string array.
 *     Free with g_strfreev().
 */
static gchar **
build_argv_strv(BaconPipelineStage *stage)
{
    GPtrArray *argv;
    gchar **result;
    guint i;

    argv = bacon_pipeline_stage_get_argv(stage);
    result = g_new0(gchar *, argv->len + 1);

    for (i = 0; i < argv->len; i++) {
        result[i] = g_strdup(g_ptr_array_index(argv, i));
    }
    result[argv->len] = NULL;

    return result;
}

gint
bacon_pipeline_execute(BaconPipeline  *self,
                       BaconShell     *shell,
                       GError       **error)
{
    BaconPipelinePrivate *priv;
    guint n_stages;
    guint i;
    int **pipes;      /* n_stages - 1 pipe pairs */
    GPid *pids;
    GArray *exit_codes;
    gint64 start_time;
    gint64 end_time;
    gint last_exit;
    gboolean all_success;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), -1);

    priv = bacon_pipeline_get_instance_private(self);
    n_stages = priv->stages->len;

    if (n_stages == 0) {
        g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                     "Empty pipeline");
        return -1;
    }

    /* Free previous result */
    if (priv->result != NULL) {
        bacon_pipeline_result_free(priv->result);
        priv->result = NULL;
    }

    start_time = g_get_monotonic_time();

    /* Allocate pipe pairs */
    pipes = NULL;
    if (n_stages > 1) {
        pipes = g_new0(int *, n_stages - 1);
        for (i = 0; i < n_stages - 1; i++) {
            pipes[i] = g_new(int, 2);
            if (pipe(pipes[i]) < 0) {
                g_set_error(error, BACON_ERROR, BACON_ERROR_PIPE,
                             "pipe() failed: %s", g_strerror(errno));
                /* Clean up already-created pipes */
                {
                    guint j;

                    for (j = 0; j < i; j++) {
                        close(pipes[j][0]);
                        close(pipes[j][1]);
                        g_free(pipes[j]);
                    }
                    g_free(pipes[i]);
                }
                g_free(pipes);
                return -1;
            }
        }
    }

    pids = g_new0(GPid, n_stages);
    exit_codes = g_array_sized_new(FALSE, TRUE, sizeof(gint), n_stages);

    /* Fork/exec each stage */
    for (i = 0; i < n_stages; i++) {
        BaconPipelineStage *stage;
        BaconExecutable *exec;

        stage = g_ptr_array_index(priv->stages, i);
        exec = bacon_pipeline_stage_get_executable(stage);

        /*
         * Single-stage non-external: run in-process.
         * External commands must fork/exec so they properly inherit
         * the terminal's stdin/stdout/stderr (fixes cat, less, etc.).
         */
        if (exec != NULL && n_stages == 1
            && !BACON_IS_EXTERNAL_COMMAND(exec)) {
            GPtrArray *argv;
            gint argc;
            gchar **argv_strv;
            gint ret;

            argv = bacon_pipeline_stage_get_argv(stage);
            argc = (gint)argv->len;
            argv_strv = build_argv_strv(stage);

            /*
             * If the executable is a BaconCommand (builtin), call
             * bacon_command_run() directly so it receives the shell
             * reference.  The BaconExecutable interface doesn't
             * carry a shell pointer, so builtins that need the
             * shell (export, cd, etc.) would get NULL otherwise.
             */
            if (BACON_IS_COMMAND(exec)) {
                ret = bacon_command_run(BACON_COMMAND(exec), argc,
                                       argv_strv, shell, error);
            } else {
                ret = bacon_executable_execute(exec, argc, argv_strv,
                                               NULL, NULL, NULL, error);
            }

            g_strfreev(argv_strv);

            {
                gint code;

                code = ret;
                g_array_append_val(exit_codes, code);
            }

            pids[i] = 0;
            continue;
        }

        /* Fork for external command (or builtin in multi-stage pipeline) */
        {
            pid_t pid;

            pid = fork();
            if (pid < 0) {
                g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
                             "fork() failed: %s", g_strerror(errno));
                /* Best-effort cleanup */
                break;
            }

            if (pid == 0) {
                /* Child process */
                gchar **argv_strv;

                /*
                 * Join the job's process group.  The first stage's
                 * PID becomes the group leader; later stages join it.
                 * Do NOT call tcsetpgrp here — the child is in a
                 * background group at this point and would get
                 * SIGTTOU (stopped).  The parent handles tcsetpgrp.
                 */
                setpgid(0, pids[0] ? pids[0] : getpid());

                /* Reset signal handlers to default */
                signal(SIGINT, SIG_DFL);
                signal(SIGQUIT, SIG_DFL);
                signal(SIGTSTP, SIG_DFL);
                signal(SIGTTIN, SIG_DFL);
                signal(SIGTTOU, SIG_DFL);
                signal(SIGCHLD, SIG_DFL);
                signal(SIGPIPE, SIG_DFL);

                /* Wire up pipe input from previous stage */
                if (i > 0) {
                    if (dup2(pipes[i - 1][0], STDIN_FILENO) == -1)
                        _exit(126);
                }

                /* Wire up pipe output to next stage */
                if (i < n_stages - 1) {
                    if (dup2(pipes[i][1], STDOUT_FILENO) == -1)
                        _exit(126);
                }

                /* Close all pipe fds */
                if (pipes != NULL) {
                    guint j;

                    for (j = 0; j < n_stages - 1; j++) {
                        close(pipes[j][0]);
                        close(pipes[j][1]);
                    }
                }

                /* Apply redirections */
                if (!apply_redirections_child(stage))
                    _exit(1);

                /* Exec */
                argv_strv = build_argv_strv(stage);
                execvp(argv_strv[0], argv_strv);

                /* If exec fails */
                _exit(BACON_EXIT_NOT_FOUND);
            }

            /* Parent — put child into the job's process group.
             * First stage (i==0): child is the group leader.
             * Later stages: join the first stage's group.
             * Then give the terminal to the job's group.
             * The shell ignores SIGTTOU so this is safe. */
            pids[i] = pid;
            {
                pid_t pgid;

                pgid = (i == 0) ? pid : pids[0];
                setpgid(pid, pgid);

                /* Give terminal to job on first stage only */
                if (i == 0 && isatty(STDIN_FILENO))
                    tcsetpgrp(STDIN_FILENO, pgid);
            }
        }
    }

    /* Close all pipe fds in the parent */
    if (pipes != NULL) {
        for (i = 0; i < n_stages - 1; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
            g_free(pipes[i]);
        }
        g_free(pipes);
    }

    /* Wait for all children and collect exit codes */
    all_success = TRUE;
    last_exit = 0;

    for (i = 0; i < n_stages; i++) {
        if (pids[i] > 0) {
            int status;
            pid_t result;
            gint code;

            do {
                result = waitpid(pids[i], &status, WUNTRACED);
            } while (result == -1 && errno == EINTR);

            if (result > 0 && WIFSTOPPED(status)) {
                /* Child was stopped (e.g. Ctrl+Z).
                 * Register with job manager. */
                BaconJobManager *jm;

                jm = bacon_shell_get_job_manager(shell);
                if (jm != NULL) {
                    BaconPipelineStage *st;
                    GPtrArray *av;
                    const gchar *cmd;

                    st = g_ptr_array_index(priv->stages, i);
                    av = bacon_pipeline_stage_get_argv(st);
                    cmd = (av != NULL && av->len > 0)
                        ? g_ptr_array_index(av, 0) : "";
                    bacon_job_manager_add_job(jm, pids[i], cmd);
                }
                code = 128 + WSTOPSIG(status);
            } else if (result > 0 && WIFEXITED(status)) {
                code = WEXITSTATUS(status);
            } else if (result > 0 && WIFSIGNALED(status)) {
                code = 128 + WTERMSIG(status);
            } else {
                code = -1;
            }

            g_array_append_val(exit_codes, code);
            last_exit = code;

            if (code != 0)
                all_success = FALSE;
        } else if (exit_codes->len <= i) {
            /* Builtin already added its exit code */
            gint zero = 0;

            g_array_append_val(exit_codes, zero);
        } else {
            gint code;

            code = g_array_index(exit_codes, gint, i);
            last_exit = code;
            if (code != 0)
                all_success = FALSE;
        }
    }

    g_free(pids);

    /* Take terminal control back from the child's process group */
    if (isatty(STDIN_FILENO))
        tcsetpgrp(STDIN_FILENO, getpgrp());

    end_time = g_get_monotonic_time();

    /* Build result */
    priv->result = bacon_pipeline_result_new(exit_codes, NULL, NULL,
                                             end_time - start_time,
                                             all_success);

    /* Populate $PIPESTATUS array in the environment */
    if (shell != NULL) {
        BaconEnvironment *env;

        env = bacon_shell_get_environment(shell);
        if (env != NULL) {
            GPtrArray *ps_arr;

            ps_arr = g_ptr_array_new_with_free_func(g_free);
            for (i = 0; i < exit_codes->len; i++) {
                g_ptr_array_add(ps_arr,
                    g_strdup_printf("%d",
                        g_array_index(exit_codes, gint, i)));
            }
            bacon_environment_set_array(env, "PIPESTATUS", ps_arr);
            g_ptr_array_unref(ps_arr);
        }

        /* pipefail: exit code is rightmost non-zero, or 0 */
        if (bacon_shell_get_flags(shell) & BACON_FLAG_PIPEFAIL) {
            gint pf_exit;

            pf_exit = 0;
            for (i = 0; i < exit_codes->len; i++) {
                gint c;

                c = g_array_index(exit_codes, gint, i);
                if (c != 0)
                    pf_exit = c;
            }
            if (pf_exit != 0)
                last_exit = pf_exit;
        }
    }

    g_array_unref(exit_codes);

    return last_exit;
}

BaconPipelineResult *
bacon_pipeline_get_result(BaconPipeline *self)
{
    BaconPipelinePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), NULL);

    priv = bacon_pipeline_get_instance_private(self);

    return priv->result;
}

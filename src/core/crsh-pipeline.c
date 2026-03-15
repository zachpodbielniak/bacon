/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline.c - Pipeline execution chain implementation */

#define CRSH_COMPILATION
#include "crsh-pipeline.h"
#include "crsh-pipeline-stage.h"
#include "crsh-environment.h"
#include "crsh-io-context.h"
#include "../interfaces/crsh-executable.h"
#include "../commands/crsh-command.h"
#include "../boxed/crsh-redirection.h"
#include "../boxed/crsh-pipeline-result.h"
#include "../crsh-types.h"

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

/**
 * SECTION:crsh-pipeline
 * @title: CrshPipeline
 * @short_description: Pipeline execution chain
 *
 * #CrshPipeline represents a chain of commands connected by pipes
 * (e.g. "ls -l | grep foo | wc -l").  Each stage is a
 * #CrshPipelineStage.  Execution creates pipe pairs between stages,
 * forks external commands, and calls builtins in-process.
 */

typedef struct _CrshPipelinePrivate CrshPipelinePrivate;

struct _CrshPipelinePrivate
{
    GPtrArray            *stages;       /* (element-type CrshPipelineStage) */
    gboolean              background;
    CrshPipelineOperator  op;
    CrshPipelineResult   *result;       /* cached result from last execute */
};

struct _CrshPipeline
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(CrshPipeline, crsh_pipeline, G_TYPE_OBJECT)

static void
crsh_pipeline_dispose(GObject *object)
{
    CrshPipelinePrivate *priv;

    priv = crsh_pipeline_get_instance_private(CRSH_PIPELINE(object));

    g_ptr_array_set_size(priv->stages, 0);

    G_OBJECT_CLASS(crsh_pipeline_parent_class)->dispose(object);
}

static void
crsh_pipeline_finalize(GObject *object)
{
    CrshPipelinePrivate *priv;

    priv = crsh_pipeline_get_instance_private(CRSH_PIPELINE(object));

    g_ptr_array_unref(priv->stages);

    if (priv->result != NULL)
        crsh_pipeline_result_free(priv->result);

    G_OBJECT_CLASS(crsh_pipeline_parent_class)->finalize(object);
}

static void
crsh_pipeline_class_init(CrshPipelineClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = crsh_pipeline_dispose;
    object_class->finalize = crsh_pipeline_finalize;
}

static void
crsh_pipeline_init(CrshPipeline *self)
{
    CrshPipelinePrivate *priv;

    priv = crsh_pipeline_get_instance_private(self);

    priv->stages = g_ptr_array_new_with_free_func(g_object_unref);
    priv->background = FALSE;
    priv->op = CRSH_PIPELINE_OP_NONE;
    priv->result = NULL;
}

CrshPipeline *
crsh_pipeline_new(void)
{
    return g_object_new(CRSH_TYPE_PIPELINE, NULL);
}

void
crsh_pipeline_add_stage(CrshPipeline      *self,
                         CrshPipelineStage *stage)
{
    CrshPipelinePrivate *priv;

    g_return_if_fail(CRSH_IS_PIPELINE(self));
    g_return_if_fail(CRSH_IS_PIPELINE_STAGE(stage));

    priv = crsh_pipeline_get_instance_private(self);

    g_ptr_array_add(priv->stages, g_object_ref(stage));
}

GPtrArray *
crsh_pipeline_get_stages(CrshPipeline *self)
{
    CrshPipelinePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE(self), NULL);

    priv = crsh_pipeline_get_instance_private(self);

    return priv->stages;
}

gboolean
crsh_pipeline_get_background(CrshPipeline *self)
{
    CrshPipelinePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE(self), FALSE);

    priv = crsh_pipeline_get_instance_private(self);

    return priv->background;
}

void
crsh_pipeline_set_background(CrshPipeline *self,
                              gboolean      background)
{
    CrshPipelinePrivate *priv;

    g_return_if_fail(CRSH_IS_PIPELINE(self));

    priv = crsh_pipeline_get_instance_private(self);

    priv->background = background;
}

CrshPipelineOperator
crsh_pipeline_get_operator(CrshPipeline *self)
{
    CrshPipelinePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE(self), CRSH_PIPELINE_OP_NONE);

    priv = crsh_pipeline_get_instance_private(self);

    return priv->op;
}

void
crsh_pipeline_set_operator(CrshPipeline         *self,
                            CrshPipelineOperator  op)
{
    CrshPipelinePrivate *priv;

    g_return_if_fail(CRSH_IS_PIPELINE(self));

    priv = crsh_pipeline_get_instance_private(self);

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
apply_redirections_child(CrshPipelineStage *stage)
{
    GPtrArray *redirs;
    guint i;
    int fd;
    int flags;

    redirs = crsh_pipeline_stage_get_redirections(stage);

    for (i = 0; i < redirs->len; i++) {
        CrshRedirection *redir;

        redir = g_ptr_array_index(redirs, i);

        switch (redir->mode) {
        case CRSH_REDIR_INPUT:
            fd = open(redir->target, O_RDONLY);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case CRSH_REDIR_OUTPUT:
            flags = O_WRONLY | O_CREAT;
            if (redir->clobber)
                flags |= O_TRUNC;
            else
                flags |= O_TRUNC;  /* TODO: noclobber check */
            fd = open(redir->target, flags, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case CRSH_REDIR_APPEND:
            fd = open(redir->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case CRSH_REDIR_ERR_OUTPUT:
            fd = open(redir->target, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case CRSH_REDIR_ERR_APPEND:
            fd = open(redir->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0)
                return FALSE;
            if (dup2(fd, redir->source_fd) < 0) {
                close(fd);
                return FALSE;
            }
            close(fd);
            break;

        case CRSH_REDIR_HEREDOC:
        case CRSH_REDIR_HERESTRING:
            {
                int pipefd[2];

                if (pipe(pipefd) < 0)
                    return FALSE;

                /* Write the heredoc content into the pipe */
                {
                    gsize target_len;
                    gssize written;

                    target_len = strlen(redir->target);
                    written = write(pipefd[1], redir->target, target_len);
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
 * @stage: a #CrshPipelineStage
 *
 * Constructs a NULL-terminated string array from the stage's argv
 * suitable for execvp().
 *
 * Returns: (transfer full): a newly-allocated string array.
 *     Free with g_strfreev().
 */
static gchar **
build_argv_strv(CrshPipelineStage *stage)
{
    GPtrArray *argv;
    gchar **result;
    guint i;

    argv = crsh_pipeline_stage_get_argv(stage);
    result = g_new0(gchar *, argv->len + 1);

    for (i = 0; i < argv->len; i++) {
        result[i] = g_strdup(g_ptr_array_index(argv, i));
    }
    result[argv->len] = NULL;

    return result;
}

gint
crsh_pipeline_execute(CrshPipeline  *self,
                       CrshShell     *shell,
                       GError       **error)
{
    CrshPipelinePrivate *priv;
    guint n_stages;
    guint i;
    int **pipes;      /* n_stages - 1 pipe pairs */
    GPid *pids;
    GArray *exit_codes;
    gint64 start_time;
    gint64 end_time;
    gint last_exit;
    gboolean all_success;

    g_return_val_if_fail(CRSH_IS_PIPELINE(self), -1);

    priv = crsh_pipeline_get_instance_private(self);
    n_stages = priv->stages->len;

    if (n_stages == 0) {
        g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
                     "Empty pipeline");
        return -1;
    }

    /* Free previous result */
    if (priv->result != NULL) {
        crsh_pipeline_result_free(priv->result);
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
                g_set_error(error, CRSH_ERROR, CRSH_ERROR_PIPE,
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
        CrshPipelineStage *stage;
        CrshExecutable *exec;

        stage = g_ptr_array_index(priv->stages, i);
        exec = crsh_pipeline_stage_get_executable(stage);

        /* Builtin: single-stage pipeline only, run in-process */
        if (exec != NULL && n_stages == 1) {
            GPtrArray *argv;
            gint argc;
            gchar **argv_strv;
            gint ret;

            argv = crsh_pipeline_stage_get_argv(stage);
            argc = (gint)argv->len;
            argv_strv = build_argv_strv(stage);

            /*
             * If the executable is a CrshCommand (builtin), call
             * crsh_command_run() directly so it receives the shell
             * reference.  The CrshExecutable interface doesn't
             * carry a shell pointer, so builtins that need the
             * shell (export, cd, etc.) would get NULL otherwise.
             */
            if (CRSH_IS_COMMAND(exec)) {
                ret = crsh_command_run(CRSH_COMMAND(exec), argc,
                                       argv_strv, shell, error);
            } else {
                ret = crsh_executable_execute(exec, argc, argv_strv,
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
                g_set_error(error, CRSH_ERROR, CRSH_ERROR_EXEC,
                             "fork() failed: %s", g_strerror(errno));
                /* Best-effort cleanup */
                break;
            }

            if (pid == 0) {
                /* Child process */
                gchar **argv_strv;

                /* Wire up pipe input from previous stage */
                if (i > 0) {
                    dup2(pipes[i - 1][0], STDIN_FILENO);
                }

                /* Wire up pipe output to next stage */
                if (i < n_stages - 1) {
                    dup2(pipes[i][1], STDOUT_FILENO);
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
                apply_redirections_child(stage);

                /* Exec */
                argv_strv = build_argv_strv(stage);
                execvp(argv_strv[0], argv_strv);

                /* If exec fails */
                _exit(CRSH_EXIT_NOT_FOUND);
            }

            /* Parent */
            pids[i] = pid;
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
                result = waitpid(pids[i], &status, 0);
            } while (result == -1 && errno == EINTR);

            if (result > 0 && WIFEXITED(status)) {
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

    end_time = g_get_monotonic_time();

    /* Build result */
    priv->result = crsh_pipeline_result_new(exit_codes, NULL, NULL,
                                             end_time - start_time,
                                             all_success);

    g_array_unref(exit_codes);

    return last_exit;
}

CrshPipelineResult *
crsh_pipeline_get_result(CrshPipeline *self)
{
    CrshPipelinePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE(self), NULL);

    priv = crsh_pipeline_get_instance_private(self);

    return priv->result;
}

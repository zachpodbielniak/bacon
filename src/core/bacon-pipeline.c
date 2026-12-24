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
#include "bacon-shell-private.h"
#include "bacon-pipeline-private.h"
#include "bacon-job-manager.h"
#include "bacon-terminal-private.h"
#include "../interfaces/bacon-executable.h"
#include "../commands/bacon-command.h"
#include "../executables/bacon-external-command.h"
#include "../module/bacon-module-manager.h"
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
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <termios.h>

extern char **environ;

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

/*
 * open_text:
 *
 * Returns a descriptor the content of a here-string or here-document can
 * be read from, or -1.  Only what a pipe takes at once goes into one:
 * nobody reads it yet, so a longer write would never return.
 */
static int
open_text(const gchar *text, gboolean newline)
{
	gsize length = strlen(text);
	FILE *file;
	int fd = -1;

	if (length < PIPE_BUF) {
		int fds[2];
		gboolean written;

		if (pipe(fds) < 0)
			return -1;
		written = write(fds[1], text, length) == (gssize)length &&
		          (!newline || write(fds[1], "\n", 1) == 1);
		close(fds[1]);
		if (written)
			return fds[0];
		close(fds[0]);
		return -1;
	}

	file = tmpfile();
	if (file == NULL)
		return -1;
	if (fwrite(text, 1, length, file) == length &&
	    (!newline || putc('\n', file) != EOF) && fflush(file) == 0 &&
	    lseek(fileno(file), 0, SEEK_SET) == 0)
		fd = dup(fileno(file));
	fclose(file);
	return fd;
}

/**
 * apply_redir_fd:
 * @redir: a redirection descriptor
 *
 * Opens or duplicates the file descriptor described by @redir and
 * dup2()s it onto the source fd.  Handles fd-to-fd targets (&N).
 *
 * Returns: the opened fd (caller must close), or -1 for fd-dup targets,
 *          or -2 on error.
 */
static int
apply_redir_fd(BaconRedirection *redir)
{
    int fd;
    int flags;

	if (g_str_equal(redir->target, "&-") &&
	    redir->mode != BACON_REDIR_HEREDOC &&
	    redir->mode != BACON_REDIR_HERESTRING) {
		if (close(redir->source_fd) < 0 && errno != EBADF)
			return -2;
		return -1;
	}

    /* fd-to-fd duplication: target starts with & */
    if (redir->mode != BACON_REDIR_HEREDOC &&
        redir->mode != BACON_REDIR_HERESTRING && redir->target[0] == '&' && g_ascii_isdigit(redir->target[1])) {
        gint64 dest_fd;

        dest_fd = g_ascii_strtoll(redir->target + 1, NULL, 10);
        if (dest_fd > G_MAXINT) {
            errno = EBADF;
            return -2;
        }
        if (dup2((gint)dest_fd, redir->source_fd) < 0)
            return -2;
        return -1;  /* no fd to close */
    }

    switch (redir->mode) {
    case BACON_REDIR_INPUT:
        fd = open(redir->target, O_RDONLY);
        break;

    case BACON_REDIR_OUTPUT:
    case BACON_REDIR_ERR_OUTPUT:
        flags = O_WRONLY | O_CREAT;
        if (redir->clobber)
            flags |= O_TRUNC;
        else
            flags |= O_EXCL;
        fd = open(redir->target, flags, 0644);
        if (fd < 0 && !redir->clobber && errno == EEXIST) {
            g_printerr("bacon: %s: cannot overwrite existing file\n",
                        redir->target);
            return -2;
        }
        break;

    case BACON_REDIR_APPEND:
    case BACON_REDIR_ERR_APPEND:
        fd = open(redir->target, O_WRONLY | O_CREAT | O_APPEND, 0644);
        break;

    case BACON_REDIR_HEREDOC:
    case BACON_REDIR_HERESTRING:
        fd = open_text(redir->target, redir->mode == BACON_REDIR_HERESTRING);
        if (fd < 0) {
            g_printerr("bacon: here-document: %s\n", g_strerror(errno));
            return -2;
        }
        break;

    default:
        return -2;
    }

    if (fd < 0) {
        g_printerr("bacon: %s: %s\n", redir->target, g_strerror(errno));
        return -2;
    }

    if (dup2(fd, redir->source_fd) < 0) {
        close(fd);
        return -2;
    }

	/* open() can itself allocate the requested (previously closed) fd. */
	return fd == redir->source_fd ? -1 : fd;
}

/**
 * apply_redirections_inprocess:
 * @stage: the pipeline stage
 * @saved_fds: (out): array of saved fd pairs (source_fd, saved_copy)
 * @n_saved: (out): number of saved pairs
 *
 * Saves the current file descriptors that will be redirected, then
 * applies all redirections.  Call restore_redirections_inprocess()
 * afterwards to undo the changes.
 *
 * Returns: %TRUE on success
 */
static gboolean
apply_redirections_inprocess(BaconPipelineStage *stage,
                             int               **saved_fds,
                             guint              *n_saved)
{
    GPtrArray *redirs;
    guint i;
    int *saves;
    guint count;
	gint save_min = 10;

    redirs = bacon_pipeline_stage_get_redirections(stage);
    if (redirs->len == 0) {
        *saved_fds = NULL;
        *n_saved = 0;
        return TRUE;
    }

    /* What is buffered was written before the redirection. */
    fflush(stdout);
    fflush(stderr);

    /* Save each unique source_fd before redirecting */
    saves = g_new(int, redirs->len * 2);
    count = 0;

	/* Saved copies must not occupy an fd named by a later redirection. */
	for (i = 0; i < redirs->len; i++) {
		BaconRedirection *redir = g_ptr_array_index(redirs, i);
		gint64 target = redir->target[0] == '&' &&
		                redir->mode != BACON_REDIR_HEREDOC &&
		                redir->mode != BACON_REDIR_HERESTRING
					  ? g_ascii_strtoll(redir->target + 1, NULL, 10) : -1;
		if (redir->source_fd == G_MAXINT || target >= G_MAXINT) {
			g_free(saves);
			return FALSE;
		}
		save_min = MAX(save_min, redir->source_fd + 1);
		save_min = MAX(save_min, (gint)target + 1);
	}

    for (i = 0; i < redirs->len; i++) {
        BaconRedirection *redir;
        int saved;
        int result;

        redir = g_ptr_array_index(redirs, i);

        /* Save the original fd */
		saved = fcntl(redir->source_fd, F_DUPFD_CLOEXEC, save_min);
		if (saved < 0 && errno != EBADF) {
            /* Restore what we saved so far */
            guint j;

			for (j = count; j > 0; j--) {
				if (saves[(j - 1) * 2 + 1] >= 0) {
					dup2(saves[(j - 1) * 2 + 1], saves[(j - 1) * 2]);
					close(saves[(j - 1) * 2 + 1]);
				} else {
					close(saves[(j - 1) * 2]);
				}
            }
            g_free(saves);
            return FALSE;
        }

        saves[count * 2]     = redir->source_fd;
        saves[count * 2 + 1] = saved;
        count++;

        /* Apply the redirection */
        result = apply_redir_fd(redir);
        if (result == -2) {
            /* Error — restore and bail */
            guint j;

			for (j = count; j > 0; j--) {
				if (saves[(j - 1) * 2 + 1] >= 0) {
					dup2(saves[(j - 1) * 2 + 1], saves[(j - 1) * 2]);
					close(saves[(j - 1) * 2 + 1]);
				} else {
					close(saves[(j - 1) * 2]);
				}
            }
            g_free(saves);
            return FALSE;
        }
        if (result >= 0)
            close(result);
    }

    *saved_fds = saves;
    *n_saved = count;
    return TRUE;
}

/**
 * restore_redirections_inprocess:
 * @saved_fds: array from apply_redirections_inprocess()
 * @n_saved: count from apply_redirections_inprocess()
 *
 * Restores original file descriptors after in-process execution.
 */
static void
restore_redirections_inprocess(int  *saved_fds,
                               guint n_saved)
{
    guint j;

    /* Flush before restoring so output goes to the redirected targets */
    fflush(stdout);
    fflush(stderr);

    /* Restore in reverse order */
    for (j = n_saved; j > 0; j--) {
        int src_fd;
        int saved;

        src_fd = saved_fds[(j - 1) * 2];
        saved  = saved_fds[(j - 1) * 2 + 1];
		if (saved >= 0) {
			dup2(saved, src_fd);
			close(saved);
		} else {
			close(src_fd);
		}
    }

    g_free(saved_fds);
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

    redirs = bacon_pipeline_stage_get_redirections(stage);

    for (i = 0; i < redirs->len; i++) {
        BaconRedirection *redir;
        int result;

        redir = g_ptr_array_index(redirs, i);

        result = apply_redir_fd(redir);
        if (result == -2)
            return FALSE;
        if (result >= 0)
            close(result);
    }

    return TRUE;
}

gboolean
bacon_pipeline_stage_redirect(BaconPipelineStage *stage, int **saved_fds,
                              guint *n_saved)
{
	return apply_redirections_inprocess(stage, saved_fds, n_saved);
}

void
bacon_pipeline_stage_restore(int *saved_fds, guint n_saved)
{
	restore_redirections_inprocess(saved_fds, n_saved);
}

/**
 * build_argv_strv:
 * @stage: a #BaconPipelineStage
 *
 * Constructs a NULL-terminated pointer array aliasing the stage's
 * argv.  The strings are owned by @stage; free only the array with
 * g_free(), not g_strfreev().
 *
 * Returns: (transfer container): a newly-allocated pointer array.
 */
static gchar **
build_argv_strv(BaconPipelineStage *stage)
{
    GPtrArray *argv;
    gchar **result;
    guint i;

    argv = bacon_pipeline_stage_get_argv(stage);
    result = g_new(gchar *, argv->len + 1);

    for (i = 0; i < argv->len; i++)
        result[i] = g_ptr_array_index(argv, i);
    result[argv->len] = NULL;

    return result;
}

/*
 * run_stage_in_child:
 *
 * Runs a stage of the shell's own in the child forked for it: source, a
 * function or a builtin.  They used to be looked up as programs, so a loop
 * or `read` could not stand in a pipeline.
 *
 * Returns: whether it was one; for a program it returns FALSE
 */
static gboolean
run_stage_in_child(BaconPipelineStage *stage, BaconShell *shell, gint *code)
{
	GPtrArray *argv = bacon_pipeline_stage_get_argv(stage);
	BaconExecutable *exec = bacon_pipeline_stage_get_executable(stage);
	g_autoptr(GError) error = NULL;

	if (shell == NULL)
		return FALSE;

	if (bacon_pipeline_stage_is_source(stage)) {
		bacon_shell_enter_child(shell);
		*code = bacon_shell_run_script(shell, g_ptr_array_index(argv, 0));
	} else if (bacon_shell_has_function(shell, g_ptr_array_index(argv, 0))) {
		bacon_shell_enter_child(shell);
		*code = bacon_shell_call_function(shell, argv);
	} else if (exec != NULL && BACON_IS_COMMAND(exec)) {
		g_autofree gchar **argv_strv = build_argv_strv(stage);

		bacon_shell_enter_child(shell);
		*code = bacon_command_run(BACON_COMMAND(exec), (gint)argv->len,
		                          argv_strv, shell, &error);
		if (error != NULL) {
			g_printerr("bacon: %s\n", error->message);
			*code = 1;
		}
	} else {
		return FALSE;
	}
	fflush(stdout);
	fflush(stderr);
	return TRUE;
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
    gboolean job_control;
    gboolean terminal_given;
    BaconModuleManager *of_mm;
    gboolean of_active;
    int of_pipe[2];
    int of_saved_stdout;

    g_return_val_if_fail(BACON_IS_PIPELINE(self), -1);

    priv = bacon_pipeline_get_instance_private(self);
    n_stages = priv->stages->len;
    job_control = shell != NULL
        && (bacon_shell_get_flags(shell)
            & (BACON_FLAG_INTERACTIVE | BACON_FLAG_MONITOR))
        && !priv->background
        && bacon_terminal_can_handoff();
    terminal_given = FALSE;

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

    /*
     * Output filtering.
     *
     * Command output normally goes straight to the descriptor this
     * process inherited, so there is nothing for a BaconOutputFilter to
     * read.  When -- and only when -- an active module provides one, the
     * pipeline's stdout is pointed at a pipe for the duration, drained
     * in the parent, passed through the filter chain and written on to
     * the real stdout.
     *
     * Gating on has_output_filter() keeps this free for everyone else:
     * with no such module the descriptor is untouched and behaviour is
     * bit-for-bit what it was.  The cost when it is on is real and worth
     * stating: children see a pipe rather than a tty, so programs that
     * probe isatty() will drop colour and switch to block buffering, and
     * full-screen programs should not be run under a filter at all.
     *
     * Both pipe ends are FD_CLOEXEC: fd 1 survives exec because dup2()
     * clears the flag on the copy, while the stray descriptors close in
     * every child that execs, so the parent's read sees EOF once the
     * writers are gone.  A stage that redirects its own stdout replaces
     * fd 1 after the fork and is therefore not captured, which is the
     * behaviour you want for `cmd > file`.
     */
    of_mm = (shell != NULL) ? bacon_shell_get_module_manager(shell) : NULL;
    of_active = (of_mm != NULL)
        && bacon_module_manager_has_output_filter(of_mm);
    of_pipe[0] = -1;
    of_pipe[1] = -1;
    of_saved_stdout = -1;

    if (of_active) {
        if (pipe(of_pipe) < 0) {
            of_active = FALSE;
        } else {
            fcntl(of_pipe[0], F_SETFD, FD_CLOEXEC);
            fcntl(of_pipe[1], F_SETFD, FD_CLOEXEC);

            of_saved_stdout = dup(STDOUT_FILENO);
            if (of_saved_stdout < 0) {
                close(of_pipe[0]);
                close(of_pipe[1]);
                of_pipe[0] = -1;
                of_pipe[1] = -1;
                of_active = FALSE;
            } else {
                fcntl(of_saved_stdout, F_SETFD, FD_CLOEXEC);
                dup2(of_pipe[1], STDOUT_FILENO);
            }
        }
    }

    /* A child that goes on as the shell flushes what it inherits. */
    fflush(stdout);
    fflush(stderr);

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
            int *saved_fds = NULL;
            guint n_saved = 0;

            argv = bacon_pipeline_stage_get_argv(stage);
            argc = (gint)argv->len;
            argv_strv = build_argv_strv(stage);

            /* Apply redirections in-process (save/restore fds) */
            if (!apply_redirections_inprocess(stage, &saved_fds, &n_saved)) {
                g_free(argv_strv);
                ret = 1;
            } else {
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

                g_free(argv_strv);

                /* Restore original fds */
                if (n_saved > 0)
                    restore_redirections_inprocess(saved_fds, n_saved);
            }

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
                if (job_control)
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

                {
                    gint code;

                    if (run_stage_in_child(stage, shell, &code))
                        _exit(code);
                }

                /* Exec.  If lookup already resolved a full path, use
                 * execve so the child does not walk PATH a second time.
                 * argv[0] stays as typed (bash does this).  Pass the
                 * shell's exported environment — prefix assignments
                 * and updates to exported vars live there, not in the
                 * process environ fork would inherit.  Fall back to
                 * execvpe/execvp if the hashed file vanished. */
                argv_strv = build_argv_strv(stage);
                {
                    gchar **envp;

                    envp = NULL;
                    if (shell != NULL)
                        envp = bacon_environment_get_environ(
                            bacon_shell_get_environment(shell));

                    if (BACON_IS_EXTERNAL_COMMAND(exec)) {
                        const gchar *resolved;

                        resolved = bacon_external_command_get_path(
                            BACON_EXTERNAL_COMMAND(exec));
                        if (resolved != NULL &&
                            strchr(resolved, '/') != NULL)
                            execve(resolved, argv_strv,
                                   envp != NULL ? envp : environ);
                    }
                    if (envp != NULL && strchr(argv_strv[0], '/') != NULL)
                        execve(argv_strv[0], argv_strv, envp);
                    execvp(argv_strv[0], argv_strv);
                }

                /* If exec fails */
				if (errno == ENOENT)
					g_printerr("bacon: %s: command not found\n", argv_strv[0]);
                _exit(BACON_EXIT_NOT_FOUND);
            }

            /* Parent — put child into the job's process group.
             * First stage (i==0): child is the group leader.
             * Later stages: join the first stage's group.
             * Then give the terminal to the job's group.
             * The shell ignores SIGTTOU so this is safe. */
            pids[i] = pid;
            if (job_control) {
                pid_t pgid;

                pgid = (i == 0) ? pid : pids[0];
                setpgid(pid, pgid);

                /* Give terminal to job on first stage only */
                if (i == 0)
                    terminal_given = tcsetpgrp(STDIN_FILENO, pgid) == 0;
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

    /*
     * Drain the capture pipe *before* reaping, so a stage producing more
     * than a pipe buffer's worth of output cannot block on write() while
     * we block in waitpid().
     */
    if (of_active) {
        GString *captured;
        gchar    buf[4096];
        gssize   n_read;
        gchar   *filtered;
        gsize    out_len;

        /* Put the real stdout back before writing anything to it. */
        dup2(of_saved_stdout, STDOUT_FILENO);
        close(of_saved_stdout);
        of_saved_stdout = -1;

        /* Drop the parent's write end so the read below can see EOF. */
        close(of_pipe[1]);
        of_pipe[1] = -1;

        captured = g_string_new(NULL);
        while ((n_read = read(of_pipe[0], buf, sizeof(buf))) > 0)
            g_string_append_len(captured, buf, n_read);

        close(of_pipe[0]);
        of_pipe[0] = -1;

        out_len = captured->len;
        filtered = bacon_module_manager_dispatch_output_filter(
                       of_mm, captured->str, captured->len, &out_len);

        if (filtered != NULL) {
            if (out_len > 0)
                (void)!write(STDOUT_FILENO, filtered, out_len);
            g_free(filtered);
        } else if (captured->len > 0) {
            (void)!write(STDOUT_FILENO, captured->str, captured->len);
        }

        g_string_free(captured, TRUE);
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
    if (terminal_given)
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

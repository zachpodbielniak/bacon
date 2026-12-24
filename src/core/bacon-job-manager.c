/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-job-manager.c - Background job tracking implementation */

#define BACON_COMPILATION
#include "bacon-job-manager.h"
#include "bacon-terminal-private.h"

#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>

/**
 * SECTION:bacon-job-manager
 * @title: BaconJobManager
 * @short_description: Background job tracking
 *
 * #BaconJobManager tracks background and suspended jobs, provides
 * methods to bring them to the foreground or resume them, and reaps
 * finished children.
 */

typedef struct _BaconJobManagerPrivate BaconJobManagerPrivate;

struct _BaconJobManagerPrivate
{
    GPtrArray *jobs;     /* (element-type BaconJob) — owned */
    guint      next_id;
};

struct _BaconJobManager
{
    GObject parent_instance;
};

enum
{
    SIGNAL_JOB_STARTED,
    SIGNAL_JOB_FINISHED,
    SIGNAL_JOB_STOPPED,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconJobManager, bacon_job_manager, G_TYPE_OBJECT)

/* ---- BaconJob helpers ---- */

void
bacon_job_free(BaconJob *job)
{
    if (job == NULL)
        return;

    g_free(job->command);
    g_free(job);
}

BaconJob *
bacon_job_copy(const BaconJob *job)
{
    BaconJob *copy;

    g_return_val_if_fail(job != NULL, NULL);

    copy = g_new0(BaconJob, 1);
    copy->id = job->id;
    copy->pid = job->pid;
    copy->command = g_strdup(job->command);
    copy->running = job->running;
    copy->stopped = job->stopped;
    copy->exit_code = job->exit_code;

    return copy;
}

static void
job_free_wrapper(gpointer data)
{
    bacon_job_free((BaconJob *)data);
}

/* ---- BaconJobManager ---- */

static void
bacon_job_manager_finalize(GObject *object)
{
    BaconJobManagerPrivate *priv;

    priv = bacon_job_manager_get_instance_private(BACON_JOB_MANAGER(object));

    g_ptr_array_unref(priv->jobs);

    G_OBJECT_CLASS(bacon_job_manager_parent_class)->finalize(object);
}

static void
bacon_job_manager_class_init(BaconJobManagerClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = bacon_job_manager_finalize;

    /**
     * BaconJobManager::job-started:
     * @self: the job manager
     * @id: the job ID
     *
     * Emitted when a new background job is registered.
     */
    signals[SIGNAL_JOB_STARTED] =
        g_signal_new("job-started",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      G_TYPE_UINT);

    /**
     * BaconJobManager::job-finished:
     * @self: the job manager
     * @id: the job ID
     * @exit_code: the exit code
     *
     * Emitted when a background job exits.
     */
    signals[SIGNAL_JOB_FINISHED] =
        g_signal_new("job-finished",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 2,
                      G_TYPE_UINT, G_TYPE_INT);

    /**
     * BaconJobManager::job-stopped:
     * @self: the job manager
     * @id: the job ID
     *
     * Emitted when a job is suspended (e.g. by SIGTSTP).
     */
    signals[SIGNAL_JOB_STOPPED] =
        g_signal_new("job-stopped",
                      G_TYPE_FROM_CLASS(klass),
                      G_SIGNAL_RUN_LAST,
                      0, NULL, NULL, NULL,
                      G_TYPE_NONE, 1,
                      G_TYPE_UINT);
}

static void
bacon_job_manager_init(BaconJobManager *self)
{
    BaconJobManagerPrivate *priv;

    priv = bacon_job_manager_get_instance_private(self);

    priv->jobs = g_ptr_array_new_with_free_func(job_free_wrapper);
    priv->next_id = 1;
}

BaconJobManager *
bacon_job_manager_new(void)
{
    return g_object_new(BACON_TYPE_JOB_MANAGER, NULL);
}

/**
 * find_job_by_id:
 * @priv: private data
 * @id: the job ID
 *
 * Returns the #BaconJob with the given @id, or %NULL.
 */
static BaconJob *
find_job_by_id(BaconJobManagerPrivate *priv, guint id)
{
    guint i;

    for (i = 0; i < priv->jobs->len; i++) {
        BaconJob *job;

        job = g_ptr_array_index(priv->jobs, i);
        if (job->id == id)
            return job;
    }

    return NULL;
}

guint
bacon_job_manager_add_job(BaconJobManager *self,
                          GPid            pid,
                          const gchar    *command)
{
    BaconJobManagerPrivate *priv;
    BaconJob *job;
    guint id;

    g_return_val_if_fail(BACON_IS_JOB_MANAGER(self), 0);
    g_return_val_if_fail(command != NULL, 0);

    priv = bacon_job_manager_get_instance_private(self);

    id = priv->next_id++;

    job = g_new0(BaconJob, 1);
    job->id = id;
    job->pid = pid;
    job->command = g_strdup(command);
    job->running = TRUE;
    job->stopped = FALSE;
    job->exit_code = -1;

    g_ptr_array_add(priv->jobs, job);

    g_signal_emit(self, signals[SIGNAL_JOB_STARTED], 0, id);

    return id;
}

GList *
bacon_job_manager_list_jobs(BaconJobManager *self)
{
    BaconJobManagerPrivate *priv;
    GList *list;
    guint i;

    g_return_val_if_fail(BACON_IS_JOB_MANAGER(self), NULL);

    priv = bacon_job_manager_get_instance_private(self);
    list = NULL;

    for (i = 0; i < priv->jobs->len; i++) {
        BaconJob *job;

        job = g_ptr_array_index(priv->jobs, i);
        list = g_list_prepend(list, bacon_job_copy(job));
    }

    return g_list_reverse(list);
}

BaconJob *
bacon_job_manager_get_job(BaconJobManager *self,
                          guint           id)
{
    BaconJobManagerPrivate *priv;
    BaconJob *job;

    g_return_val_if_fail(BACON_IS_JOB_MANAGER(self), NULL);

    priv = bacon_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL)
        return NULL;

    return bacon_job_copy(job);
}

/* A job started without job control is in the group of the shell. */
static void
continue_job(BaconJob *job)
{
	if (getpgid(job->pid) == job->pid)
		kill(-job->pid, SIGCONT);
	else
		kill(job->pid, SIGCONT);
}

void
bacon_job_manager_foreground(BaconJobManager *self,
                             guint           id)
{
    BaconJobManagerPrivate *priv;
    BaconJob *job;
    int status;
    pid_t result;
    gboolean terminal_given;

    g_return_if_fail(BACON_IS_JOB_MANAGER(self));

    priv = bacon_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL) {
        g_warning("bacon_job_manager_foreground: no such job %u", id);
        return;
    }

    if (!job->running && !job->stopped)
        return;

    /* Give the terminal to the job's process group */
    terminal_given = bacon_terminal_can_handoff()
        && tcsetpgrp(STDIN_FILENO, job->pid) == 0;

    /* If stopped, resume it */
    if (job->stopped) {
		continue_job(job);
        job->stopped = FALSE;
        job->running = TRUE;
    }

    /* Wait for it to finish or stop again */
    do {
        result = waitpid(job->pid, &status, WUNTRACED);
    } while (result == -1 && errno == EINTR);

    /* Take terminal back */
    if (terminal_given)
        tcsetpgrp(STDIN_FILENO, getpgrp());

    if (result > 0) {
        if (WIFEXITED(status)) {
            job->running = FALSE;
            job->exit_code = WEXITSTATUS(status);
            g_signal_emit(self, signals[SIGNAL_JOB_FINISHED], 0,
                          job->id, job->exit_code);
        } else if (WIFSIGNALED(status)) {
            job->running = FALSE;
            job->exit_code = 128 + WTERMSIG(status);
            g_signal_emit(self, signals[SIGNAL_JOB_FINISHED], 0,
                          job->id, job->exit_code);
        } else if (WIFSTOPPED(status)) {
            job->stopped = TRUE;
            job->running = FALSE;
            g_signal_emit(self, signals[SIGNAL_JOB_STOPPED], 0, job->id);
        }
    }
}

void
bacon_job_manager_background(BaconJobManager *self,
                              guint           id)
{
    BaconJobManagerPrivate *priv;
    BaconJob *job;

    g_return_if_fail(BACON_IS_JOB_MANAGER(self));

    priv = bacon_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL) {
        g_warning("bacon_job_manager_background: no such job %u", id);
        return;
    }

    if (job->stopped) {
		continue_job(job);
        job->stopped = FALSE;
        job->running = TRUE;
    }
}

gboolean
bacon_job_manager_remove_job(BaconJobManager *self,
                              guint           id)
{
    BaconJobManagerPrivate *priv;
    guint i;

    g_return_val_if_fail(BACON_IS_JOB_MANAGER(self), FALSE);

    priv = bacon_job_manager_get_instance_private(self);

    for (i = 0; i < priv->jobs->len; i++) {
        BaconJob *job;

        job = g_ptr_array_index(priv->jobs, i);
        if (job->id == id) {
            g_ptr_array_remove_index(priv->jobs, i);
            return TRUE;
        }
    }

    return FALSE;
}

void
bacon_job_manager_reap(BaconJobManager *self)
{
    BaconJobManagerPrivate *priv;
    guint i;

    g_return_if_fail(BACON_IS_JOB_MANAGER(self));

    priv = bacon_job_manager_get_instance_private(self);

    for (i = 0; i < priv->jobs->len; i++) {
        BaconJob *job;
        int status;
        pid_t result;

        job = g_ptr_array_index(priv->jobs, i);

        if (!job->running && !job->stopped)
            continue;

        result = waitpid(job->pid, &status, WNOHANG | WUNTRACED);

        if (result == 0)
            continue;

        if (result == -1) {
            if (errno != ECHILD)
                g_warning("waitpid(%d): %s", (int)job->pid,
                          g_strerror(errno));
            /* Process already reaped or doesn't exist */
            job->running = FALSE;
            continue;
        }

        if (WIFEXITED(status)) {
            job->running = FALSE;
            job->exit_code = WEXITSTATUS(status);
            g_signal_emit(self, signals[SIGNAL_JOB_FINISHED], 0,
                          job->id, job->exit_code);
        } else if (WIFSIGNALED(status)) {
            job->running = FALSE;
            job->exit_code = 128 + WTERMSIG(status);
            g_signal_emit(self, signals[SIGNAL_JOB_FINISHED], 0,
                          job->id, job->exit_code);
        } else if (WIFSTOPPED(status)) {
            job->stopped = TRUE;
            job->running = FALSE;
            g_signal_emit(self, signals[SIGNAL_JOB_STOPPED], 0, job->id);
        }
    }
}

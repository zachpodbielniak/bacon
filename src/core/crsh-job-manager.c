/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-job-manager.c - Background job tracking implementation */

#define CRSH_COMPILATION
#include "crsh-job-manager.h"

#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#include <string.h>

/**
 * SECTION:crsh-job-manager
 * @title: CrshJobManager
 * @short_description: Background job tracking
 *
 * #CrshJobManager tracks background and suspended jobs, provides
 * methods to bring them to the foreground or resume them, and reaps
 * finished children.
 */

typedef struct _CrshJobManagerPrivate CrshJobManagerPrivate;

struct _CrshJobManagerPrivate
{
    GPtrArray *jobs;     /* (element-type CrshJob) — owned */
    guint      next_id;
};

struct _CrshJobManager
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

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(CrshJobManager, crsh_job_manager, G_TYPE_OBJECT)

/* ---- CrshJob helpers ---- */

void
crsh_job_free(CrshJob *job)
{
    if (job == NULL)
        return;

    g_free(job->command);
    g_free(job);
}

CrshJob *
crsh_job_copy(const CrshJob *job)
{
    CrshJob *copy;

    g_return_val_if_fail(job != NULL, NULL);

    copy = g_new0(CrshJob, 1);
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
    crsh_job_free((CrshJob *)data);
}

/* ---- CrshJobManager ---- */

static void
crsh_job_manager_finalize(GObject *object)
{
    CrshJobManagerPrivate *priv;

    priv = crsh_job_manager_get_instance_private(CRSH_JOB_MANAGER(object));

    g_ptr_array_unref(priv->jobs);

    G_OBJECT_CLASS(crsh_job_manager_parent_class)->finalize(object);
}

static void
crsh_job_manager_class_init(CrshJobManagerClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = crsh_job_manager_finalize;

    /**
     * CrshJobManager::job-started:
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
     * CrshJobManager::job-finished:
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
     * CrshJobManager::job-stopped:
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
crsh_job_manager_init(CrshJobManager *self)
{
    CrshJobManagerPrivate *priv;

    priv = crsh_job_manager_get_instance_private(self);

    priv->jobs = g_ptr_array_new_with_free_func(job_free_wrapper);
    priv->next_id = 1;
}

CrshJobManager *
crsh_job_manager_new(void)
{
    return g_object_new(CRSH_TYPE_JOB_MANAGER, NULL);
}

/**
 * find_job_by_id:
 * @priv: private data
 * @id: the job ID
 *
 * Returns the #CrshJob with the given @id, or %NULL.
 */
static CrshJob *
find_job_by_id(CrshJobManagerPrivate *priv, guint id)
{
    guint i;

    for (i = 0; i < priv->jobs->len; i++) {
        CrshJob *job;

        job = g_ptr_array_index(priv->jobs, i);
        if (job->id == id)
            return job;
    }

    return NULL;
}

guint
crsh_job_manager_add_job(CrshJobManager *self,
                          GPid            pid,
                          const gchar    *command)
{
    CrshJobManagerPrivate *priv;
    CrshJob *job;
    guint id;

    g_return_val_if_fail(CRSH_IS_JOB_MANAGER(self), 0);
    g_return_val_if_fail(command != NULL, 0);

    priv = crsh_job_manager_get_instance_private(self);

    id = priv->next_id++;

    job = g_new0(CrshJob, 1);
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
crsh_job_manager_list_jobs(CrshJobManager *self)
{
    CrshJobManagerPrivate *priv;
    GList *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_JOB_MANAGER(self), NULL);

    priv = crsh_job_manager_get_instance_private(self);
    list = NULL;

    for (i = 0; i < priv->jobs->len; i++) {
        CrshJob *job;

        job = g_ptr_array_index(priv->jobs, i);
        list = g_list_prepend(list, crsh_job_copy(job));
    }

    return g_list_reverse(list);
}

CrshJob *
crsh_job_manager_get_job(CrshJobManager *self,
                          guint           id)
{
    CrshJobManagerPrivate *priv;
    CrshJob *job;

    g_return_val_if_fail(CRSH_IS_JOB_MANAGER(self), NULL);

    priv = crsh_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL)
        return NULL;

    return crsh_job_copy(job);
}

void
crsh_job_manager_foreground(CrshJobManager *self,
                             guint           id)
{
    CrshJobManagerPrivate *priv;
    CrshJob *job;
    int status;
    pid_t result;

    g_return_if_fail(CRSH_IS_JOB_MANAGER(self));

    priv = crsh_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL) {
        g_warning("crsh_job_manager_foreground: no such job %u", id);
        return;
    }

    if (!job->running && !job->stopped)
        return;

    /* If stopped, resume it */
    if (job->stopped) {
        kill(job->pid, SIGCONT);
        job->stopped = FALSE;
        job->running = TRUE;
    }

    /* Wait for it to finish */
    do {
        result = waitpid(job->pid, &status, WUNTRACED);
    } while (result == -1 && errno == EINTR);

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
crsh_job_manager_background(CrshJobManager *self,
                              guint           id)
{
    CrshJobManagerPrivate *priv;
    CrshJob *job;

    g_return_if_fail(CRSH_IS_JOB_MANAGER(self));

    priv = crsh_job_manager_get_instance_private(self);

    job = find_job_by_id(priv, id);
    if (job == NULL) {
        g_warning("crsh_job_manager_background: no such job %u", id);
        return;
    }

    if (job->stopped) {
        kill(job->pid, SIGCONT);
        job->stopped = FALSE;
        job->running = TRUE;
    }
}

void
crsh_job_manager_reap(CrshJobManager *self)
{
    CrshJobManagerPrivate *priv;
    guint i;

    g_return_if_fail(CRSH_IS_JOB_MANAGER(self));

    priv = crsh_job_manager_get_instance_private(self);

    for (i = 0; i < priv->jobs->len; i++) {
        CrshJob *job;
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

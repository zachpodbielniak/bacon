/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-starship-module.c - Starship cross-shell prompt integration
 *
 * This module implements BaconPromptProvider to render prompts via
 * the starship binary (https://starship.rs).  It sets STARSHIP_SHELL=bacon
 * and passes --status, --jobs and --cmd-duration to reflect shell state.
 *
 * ANSI escape sequences in the output are wrapped in readline's
 * \001/\002 markers so that line length calculation works correctly.
 *
 * Usage: set prompt_format="" in ~/.config/bacon/config to let starship
 * render the entire prompt.  If prompt_format is non-empty, starship
 * output is appended as a segment.
 */

#define BACON_COMPILATION
#include "bacon-starship-module.h"
#include <interfaces/bacon-prompt-provider.h>
#include <interfaces/bacon-pipeline-observer.h>
#include <core/bacon-shell.h>
#include <core/bacon-job-manager.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <stdlib.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconStarshipModule
{
    BaconModule  parent_instance;

    gchar       *starship_path;    /* resolved path to starship binary */
    gboolean     available;        /* TRUE if starship was found       */
	gint64       start_time;       /* monotonic pipeline start (us) */
	gint64       last_duration;    /* elapsed milliseconds */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_starship_module_prompt_provider_init(BaconPromptProviderInterface *iface);
static void bacon_starship_module_pipeline_observer_init(BaconPipelineObserverInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconStarshipModule, bacon_starship_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PIPELINE_OBSERVER,
                          bacon_starship_module_pipeline_observer_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PROMPT_PROVIDER,
                          bacon_starship_module_prompt_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * wrap_ansi_for_readline:
 *
 * Wraps ANSI escape sequences (CSI and OSC) in readline's \001/\002
 * non-printing markers so that readline calculates visible prompt
 * width correctly.
 *
 * CSI sequences: ESC [ ... <final byte 0x40-0x7E>
 * OSC sequences: ESC ] ... (terminated by BEL or ST)
 *
 * Returns: (transfer full): readline-safe prompt string
 */
static gchar *
wrap_ansi_for_readline(const gchar *raw)
{
    GString *out;
    const gchar *p;

    if (raw == NULL)
        return g_strdup("");

    out = g_string_sized_new(strlen(raw) + 64);

    for (p = raw; *p != '\0'; p++)
    {
        if (*p == '\033')  /* ESC */
        {
            g_string_append_c(out, '\001');  /* RL_PROMPT_START_IGNORE */

            if (*(p + 1) == '[')
            {
                /* CSI sequence: ESC [ ... <final byte 0x40-0x7E> */
                g_string_append_c(out, *p++);  /* ESC */
                g_string_append_c(out, *p++);  /* [   */

                while (*p != '\0' && (*p < 0x40 || *p > 0x7E))
                {
                    g_string_append_c(out, *p);
                    p++;
                }

                if (*p != '\0')
                    g_string_append_c(out, *p);  /* final byte */
            }
            else if (*(p + 1) == ']')
            {
                /* OSC sequence: ESC ] ... (BEL or ESC \) */
                g_string_append_c(out, *p++);  /* ESC */
                g_string_append_c(out, *p++);  /* ]   */

                while (*p != '\0')
                {
                    g_string_append_c(out, *p);
                    if (*p == '\007')  /* BEL terminates OSC */
                        break;
                    if (*p == '\033' && *(p + 1) == '\\')
                    {
                        p++;
                        g_string_append_c(out, *p);  /* \ */
                        break;
                    }
                    p++;
                }
            }
            else
            {
                /* Other ESC sequence (2-char) */
                g_string_append_c(out, *p);
                if (*(p + 1) != '\0')
                {
                    p++;
                    g_string_append_c(out, *p);
                }
            }

            g_string_append_c(out, '\002');  /* RL_PROMPT_END_IGNORE */
        }
        else
        {
            g_string_append_c(out, *p);
        }
    }

    return g_string_free(out, FALSE);
}

/*
 * count_active_jobs:
 *
 * Returns the number of running or stopped background jobs.
 */
static guint
count_active_jobs(BaconShell *shell)
{
    BaconJobManager *jm;
    GList *jobs, *l;
    guint count = 0;

    jm = bacon_shell_get_job_manager(shell);
    if (jm == NULL)
        return 0;

    jobs = bacon_job_manager_list_jobs(jm);
    for (l = jobs; l != NULL; l = l->next)
    {
        BaconJob *job = l->data;

        if (job->running || job->stopped)
            count++;
        bacon_job_free(job);
    }
    g_list_free(jobs);

    return count;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_starship_module_activate(BaconModule *module)
{
    BaconStarshipModule *self = BACON_STARSHIP_MODULE(module);

	self->start_time = 0;
	self->last_duration = 0;
    self->starship_path = g_find_program_in_path("starship");
    self->available     = (self->starship_path != NULL);

    if (!self->available)
        g_warning("starship module: 'starship' binary not found in PATH");

    /* Tell starship we're a custom shell */
    g_setenv("STARSHIP_SHELL", "bacon", TRUE);

    return self->available;
}

static void
bacon_starship_module_deactivate(BaconModule *module)
{
    BaconStarshipModule *self = BACON_STARSHIP_MODULE(module);

    g_clear_pointer(&self->starship_path, g_free);
    self->available = FALSE;
	self->start_time = 0;
	self->last_duration = 0;
}

static const gchar *
bacon_starship_module_get_name(BaconModule *module)
{
    (void)module;
    return "starship";
}

static const gchar *
bacon_starship_module_get_description(BaconModule *module)
{
    (void)module;
    return "Starship cross-shell prompt (https://starship.rs)";
}

/* ── BaconPromptProvider ────────────────────────────────────────────── */

static gchar *
bacon_starship_module_render_prompt(BaconPromptProvider *provider,
                                   gpointer            shell)
{
    BaconStarshipModule *self = BACON_STARSHIP_MODULE(provider);
    gchar  *cmdline;
    gchar  *raw_output = NULL;
    gchar  *wrapped;
    gint    exit_code;
    guint   n_jobs;
    gint    status;

    if (!self->available)
        return g_strdup("");

    /* Gather shell state */
    exit_code = bacon_shell_get_last_exit_code(BACON_SHELL(shell));
    n_jobs    = count_active_jobs(BACON_SHELL(shell));

    cmdline = g_strdup_printf("%s prompt --status=%d --jobs=%u --cmd-duration=%" G_GINT64_FORMAT,
                              self->starship_path, exit_code, n_jobs,
                              self->last_duration);

    if (!g_spawn_command_line_sync(cmdline, &raw_output, NULL, &status, NULL))
    {
        g_free(cmdline);
        g_free(raw_output);
        return g_strdup("$ ");
    }
    g_free(cmdline);

    if (!g_spawn_check_wait_status(status, NULL))
    {
        g_free(raw_output);
        return g_strdup("$ ");
    }

    /* Strip trailing newline if present — readline adds its own */
    if (raw_output != NULL)
    {
        gsize len = strlen(raw_output);
        while (len > 0 && (raw_output[len - 1] == '\n' ||
                           raw_output[len - 1] == '\r'))
            raw_output[--len] = '\0';
    }

    /* Wrap ANSI escapes for readline */
    wrapped = wrap_ansi_for_readline(raw_output);
    g_free(raw_output);

    return wrapped;
}

static void
bacon_starship_module_prompt_provider_init(BaconPromptProviderInterface *iface)
{
    iface->render_prompt = bacon_starship_module_render_prompt;
}

/* Track the same pipeline interval as timer, without its display threshold. */
static void
bacon_starship_module_on_stage_started(BaconPipelineObserver *observer,
                                     gpointer               pipeline,
                                     guint                  stage_index)
{
	BaconStarshipModule *self = BACON_STARSHIP_MODULE(observer);

	(void)pipeline;
	if (stage_index == 0)
	{
		self->start_time = g_get_monotonic_time();
		self->last_duration = 0;
	}
}

/* Each completion extends the duration from the first stage's start. */
static void
bacon_starship_module_on_stage_completed(BaconPipelineObserver *observer,
                                       gpointer               pipeline,
                                       guint                  stage_index,
                                       gint                   exit_code)
{
	BaconStarshipModule *self = BACON_STARSHIP_MODULE(observer);

	(void)pipeline;
	(void)stage_index;
	(void)exit_code;
	if (self->start_time > 0)
		self->last_duration = (g_get_monotonic_time() - self->start_time) / 1000;
}

/* Register both ends of the pipeline timing interval. */
static void
bacon_starship_module_pipeline_observer_init(BaconPipelineObserverInterface *iface)
{
	iface->on_stage_started = bacon_starship_module_on_stage_started;
	iface->on_stage_completed = bacon_starship_module_on_stage_completed;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_starship_module_finalize(GObject *object)
{
    BaconStarshipModule *self = BACON_STARSHIP_MODULE(object);

    g_free(self->starship_path);

    G_OBJECT_CLASS(bacon_starship_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_starship_module_class_init(BaconStarshipModuleClass *klass)
{
    GObjectClass     *object_class = G_OBJECT_CLASS(klass);
    BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

    object_class->finalize = bacon_starship_module_finalize;

    module_class->activate        = bacon_starship_module_activate;
    module_class->deactivate      = bacon_starship_module_deactivate;
    module_class->get_name        = bacon_starship_module_get_name;
    module_class->get_description = bacon_starship_module_get_description;
}

static void
bacon_starship_module_init(BaconStarshipModule *self)
{
    self->starship_path = NULL;
    self->available     = FALSE;

    /* High priority so starship renders before other prompt providers */
    bacon_module_set_priority(BACON_MODULE(self),
                              BACON_MODULE_PRIORITY_HIGH);
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
    return BACON_TYPE_STARSHIP_MODULE;
}

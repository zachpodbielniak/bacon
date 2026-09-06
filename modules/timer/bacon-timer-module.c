/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-timer-module.c - Command execution timer with prompt display
 *
 * This module implements BaconPipelineObserver to track pipeline
 * execution duration, and BaconPromptProvider to display the elapsed
 * time in the prompt when a command takes longer than 2 seconds.
 */

#define BACON_COMPILATION
#include "bacon-timer-module.h"
#include <interfaces/bacon-pipeline-observer.h>
#include <interfaces/bacon-prompt-provider.h>
#include <core/bacon-shell.h>
#include <module/bacon-module-manager.h>
#include <bacon-types.h>

#include <gmodule.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconTimerModule
{
	BaconModule  parent_instance;

	gint64       start_time;      /* monotonic time at pipeline start (us) */
	gdouble      last_duration;   /* last completed duration in seconds */
	gboolean     has_duration;    /* TRUE if last_duration is valid */
};

/* threshold in seconds: only show if command took longer than this */
#define TIMER_THRESHOLD_SECS 2.0

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_timer_module_pipeline_observer_init(BaconPipelineObserverInterface *iface);
static void bacon_timer_module_prompt_provider_init(BaconPromptProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconTimerModule, bacon_timer_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PIPELINE_OBSERVER,
                          bacon_timer_module_pipeline_observer_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PROMPT_PROVIDER,
                          bacon_timer_module_prompt_provider_init))

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_timer_module_activate(BaconModule *module)
{
	BaconTimerModule *self = BACON_TIMER_MODULE(module);

	self->start_time   = 0;
	self->last_duration = 0.0;
	self->has_duration  = FALSE;
	return TRUE;
}

static void
bacon_timer_module_deactivate(BaconModule *module)
{
	BaconTimerModule *self = BACON_TIMER_MODULE(module);

	self->start_time   = 0;
	self->last_duration = 0.0;
	self->has_duration  = FALSE;
}

static const gchar *
bacon_timer_module_get_name(BaconModule *module)
{
	(void)module;
	return "timer";
}

static const gchar *
bacon_timer_module_get_description(BaconModule *module)
{
	(void)module;
	return "Shows command execution duration in the prompt";
}

/* ── BaconPipelineObserver ─────────────────────────────────────────── */

static void
bacon_timer_module_on_stage_started(BaconPipelineObserver *self,
                                    gpointer              pipeline,
                                    guint                 stage_index)
{
	BaconTimerModule *mod = BACON_TIMER_MODULE(self);

	(void)pipeline;

	/* record start time on the first stage only */
	if (stage_index == 0)
	{
		mod->start_time = g_get_monotonic_time();
		mod->has_duration = FALSE;
	}
}

static void
bacon_timer_module_on_stage_completed(BaconPipelineObserver *self,
                                     gpointer              pipeline,
                                     guint                 stage_index,
                                     gint                  exit_code)
{
	BaconTimerModule *mod = BACON_TIMER_MODULE(self);
	gint64 now;
	gdouble elapsed;

	(void)pipeline;
	(void)stage_index;
	(void)exit_code;

	/*
	 * Update duration on every stage completion so we capture
	 * the total pipeline time (from first stage start to last
	 * stage completion).
	 */
	if (mod->start_time > 0)
	{
		now = g_get_monotonic_time();
		elapsed = (gdouble)(now - mod->start_time) / 1000000.0;

		if (elapsed >= TIMER_THRESHOLD_SECS)
		{
			mod->last_duration = elapsed;
			mod->has_duration = TRUE;
		}
		else
		{
			mod->has_duration = FALSE;
		}
	}
}

static void
bacon_timer_module_pipeline_observer_init(BaconPipelineObserverInterface *iface)
{
	iface->on_stage_started   = bacon_timer_module_on_stage_started;
	iface->on_stage_completed = bacon_timer_module_on_stage_completed;
}

/* ── BaconPromptProvider ───────────────────────────────────────────── */

static gchar *
bacon_timer_module_render_prompt(BaconPromptProvider *provider,
                                gpointer            shell)
{
	BaconTimerModule *self = BACON_TIMER_MODULE(provider);
	BaconModuleManager *manager;
	BaconModule *starship;

	if (!self->has_duration)
		return NULL;

	/* clear for next round */
	self->has_duration = FALSE;

	/* Starship owns duration placement; still consume this one-shot value. */
	if (shell != NULL)
	{
		manager = bacon_shell_get_module_manager(BACON_SHELL(shell));
		starship = bacon_module_manager_get_module(manager, "starship");
		if (starship != NULL && bacon_module_is_active(starship))
			return NULL;
	}

	if (self->last_duration >= 60.0)
	{
		gint minutes = (gint)(self->last_duration / 60.0);
		gdouble secs = self->last_duration - (minutes * 60.0);
		return g_strdup_printf(" took %dm%.1fs", minutes, secs);
	}

	return g_strdup_printf(" took %.1fs", self->last_duration);
}

static void
bacon_timer_module_prompt_provider_init(BaconPromptProviderInterface *iface)
{
	iface->render_prompt = bacon_timer_module_render_prompt;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_timer_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_timer_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_timer_module_class_init(BaconTimerModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_timer_module_finalize;

	module_class->activate        = bacon_timer_module_activate;
	module_class->deactivate      = bacon_timer_module_deactivate;
	module_class->get_name        = bacon_timer_module_get_name;
	module_class->get_description = bacon_timer_module_get_description;
}

static void
bacon_timer_module_init(BaconTimerModule *self)
{
	self->start_time   = 0;
	self->last_duration = 0.0;
	self->has_duration  = FALSE;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_TIMER_MODULE;
}

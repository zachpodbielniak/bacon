/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-systemd-module.c - Systemd integration
 *
 * This module extends BaconModule and implements:
 *   - BaconStartupShutdown:    detects systemd on startup
 *   - BaconCompletionProvider:  tab-completes systemctl subcommands
 *                                and unit names
 */

#define BACON_COMPILATION
#include "bacon-systemd-module.h"
#include <interfaces/bacon-startup-shutdown.h>
#include <interfaces/bacon-completion-provider.h>
#include <boxed/bacon-completion.h>
#include <core/bacon-shell.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── systemctl subcommands ─────────────────────────────────────────── */

static const gchar * const systemctl_subcommands[] =
{
	"start", "stop", "restart", "reload", "enable", "disable",
	"status", "is-active", "is-enabled", "is-failed",
	"mask", "unmask", "daemon-reload", "daemon-reexec",
	"list-units", "list-unit-files", "list-sockets", "list-timers",
	"show", "cat", "edit", "reset-failed", "isolate",
	"kill", "freeze", "thaw", "set-property",
	NULL
};

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconSystemdModule
{
	BaconModule  parent_instance;

	gboolean     under_systemd;  /* TRUE if running under systemd */
	GPtrArray   *unit_cache;     /* cached unit names */
	gint64       cache_time;     /* monotonic time of last cache */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_systemd_module_startup_shutdown_init    (BaconStartupShutdownInterface    *iface);
static void bacon_systemd_module_completion_provider_init (BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconSystemdModule, bacon_systemd_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_systemd_module_startup_shutdown_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_systemd_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/* cache lifetime: 60 seconds */
#define CACHE_TTL_USEC (60 * G_USEC_PER_SEC)

/*
 * refresh_unit_cache:
 *
 * Queries systemctl for unit names and caches them.
 */
static void
refresh_unit_cache(BaconSystemdModule *self)
{
	gchar  *out = NULL;
	gchar **lines;
	gchar **iter;
	gint    status;

	/* clear old cache */
	if (self->unit_cache != NULL)
		g_ptr_array_unref(self->unit_cache);
	self->unit_cache = g_ptr_array_new_with_free_func(g_free);

	if (!g_spawn_command_line_sync(
		"systemctl list-units --no-pager --no-legend --plain -q 2>/dev/null",
		&out, NULL, &status, NULL))
	{
		g_free(out);
		return;
	}

	if (out == NULL)
		return;

	lines = g_strsplit(out, "\n", -1);
	g_free(out);

	for (iter = lines; *iter != NULL; iter++)
	{
		gchar *line = *iter;
		gchar *space;

		g_strstrip(line);
		if (line[0] == '\0')
			continue;

		/* first column is unit name */
		space = strchr(line, ' ');
		if (space != NULL)
			*space = '\0';

		g_ptr_array_add(self->unit_cache, g_strdup(line));
	}

	g_strfreev(lines);
	self->cache_time = g_get_monotonic_time();
}

static void
ensure_cache(BaconSystemdModule *self)
{
	gint64 now = g_get_monotonic_time();

	if (self->unit_cache == NULL ||
	    (now - self->cache_time) > CACHE_TTL_USEC)
	{
		refresh_unit_cache(self);
	}
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_systemd_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_systemd_module_deactivate(BaconModule *module)
{
	BaconSystemdModule *self = BACON_SYSTEMD_MODULE(module);

	if (self->unit_cache != NULL)
	{
		g_ptr_array_unref(self->unit_cache);
		self->unit_cache = NULL;
	}
	self->under_systemd = FALSE;
}

static const gchar *
bacon_systemd_module_get_name(BaconModule *module)
{
	(void)module;
	return "systemd";
}

static const gchar *
bacon_systemd_module_get_description(BaconModule *module)
{
	(void)module;
	return "Systemd integration and systemctl completions";
}

/* ── BaconStartupShutdown ──────────────────────────────────────────── */

static void
bacon_systemd_module_on_startup(BaconStartupShutdown *iface,
                                gpointer              shell)
{
	BaconSystemdModule *self = BACON_SYSTEMD_MODULE(iface);

	(void)shell;

	/* detect systemd by checking for /run/systemd/system */
	self->under_systemd = g_file_test("/run/systemd/system",
	                                   G_FILE_TEST_IS_DIR);

	if (self->under_systemd)
	{
		/* pre-populate cache */
		refresh_unit_cache(self);
	}
}

static void
bacon_systemd_module_on_shutdown(BaconStartupShutdown *iface,
                                 gpointer              shell)
{
	(void)iface;
	(void)shell;
}

static void
bacon_systemd_module_startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_systemd_module_on_startup;
	iface->on_shutdown = bacon_systemd_module_on_shutdown;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

static GPtrArray *
bacon_systemd_module_complete(BaconCompletionProvider *provider,
                              const gchar            *line,
                              guint                   cursor_pos)
{
	BaconSystemdModule *self = BACON_SYSTEMD_MODULE(provider);
	GPtrArray     *results;
	const gchar   *prefix;
	const gchar   *last_space;
	gsize          prefix_len;
	gchar        **words;
	guint          n_words;

	(void)cursor_pos;

	if (!g_str_has_prefix(line, "systemctl "))
		return NULL;

	words = g_strsplit(line, " ", -1);
	n_words = g_strv_length(words);

	results = g_ptr_array_new_with_free_func((GDestroyNotify)bacon_completion_free);

	if (n_words <= 2)
	{
		/* completing subcommand */
		const gchar * const *subcmd;

		prefix = (n_words == 2) ? words[1] : "";
		prefix_len = strlen(prefix);

		for (subcmd = systemctl_subcommands; *subcmd != NULL; subcmd++)
		{
			if (prefix_len == 0 || g_str_has_prefix(*subcmd, prefix))
			{
				BaconCompletion *comp;
				comp = bacon_completion_new(*subcmd, *subcmd,
				                            "systemctl command",
				                            BACON_COMPLETION_CUSTOM);
				g_ptr_array_add(results, comp);
			}
		}
	}
	else
	{
		/* completing unit name */
		guint i;

		last_space = strrchr(line, ' ');
		prefix     = (last_space != NULL) ? last_space + 1 : "";
		prefix_len = strlen(prefix);

		ensure_cache(self);

		if (self->unit_cache != NULL)
		{
			for (i = 0; i < self->unit_cache->len; i++)
			{
				const gchar *unit;
				unit = g_ptr_array_index(self->unit_cache, i);

				if (prefix_len == 0 || g_str_has_prefix(unit, prefix))
				{
					BaconCompletion *comp;
					comp = bacon_completion_new(unit, unit,
					                            "systemd unit",
					                            BACON_COMPLETION_CUSTOM);
					g_ptr_array_add(results, comp);
				}
			}
		}
	}

	g_strfreev(words);

	if (results->len == 0)
	{
		g_ptr_array_unref(results);
		return NULL;
	}

	return results;
}

static void
bacon_systemd_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_systemd_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_systemd_module_finalize(GObject *object)
{
	BaconSystemdModule *self = BACON_SYSTEMD_MODULE(object);

	if (self->unit_cache != NULL)
		g_ptr_array_unref(self->unit_cache);

	G_OBJECT_CLASS(bacon_systemd_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_systemd_module_class_init(BaconSystemdModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_systemd_module_finalize;

	module_class->activate        = bacon_systemd_module_activate;
	module_class->deactivate      = bacon_systemd_module_deactivate;
	module_class->get_name        = bacon_systemd_module_get_name;
	module_class->get_description = bacon_systemd_module_get_description;
}

static void
bacon_systemd_module_init(BaconSystemdModule *self)
{
	self->under_systemd = FALSE;
	self->unit_cache    = NULL;
	self->cache_time    = 0;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_SYSTEMD_MODULE;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-sudo-bang-module.c - Escape+Escape to prepend/toggle sudo
 *
 * This module implements BaconStartupShutdown to install a readline
 * keybinding on startup.  Pressing Escape twice toggles "sudo " at
 * the beginning of the current readline buffer.
 */

#define BACON_COMPILATION
#include "bacon-sudo-bang-module.h"
#include <interfaces/bacon-startup-shutdown.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <stdio.h>
#include <readline/readline.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconSudoBangModule
{
	BaconModule  parent_instance;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_sudo_bang_module_startup_shutdown_init(BaconStartupShutdownInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconSudoBangModule, bacon_sudo_bang_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
                          bacon_sudo_bang_module_startup_shutdown_init))

/* ── readline callback ─────────────────────────────────────────────── */

#define SUDO_PREFIX "sudo "
#define SUDO_PREFIX_LEN 5

static int
toggle_sudo_cb(int count, int key)
{
	const char *line;
	char *new_line;

	(void)count;
	(void)key;

	line = rl_line_buffer;
	if (line == NULL)
		return 0;

	if (strncmp(line, SUDO_PREFIX, SUDO_PREFIX_LEN) == 0)
	{
		/* remove "sudo " prefix */
		new_line = g_strdup(line + SUDO_PREFIX_LEN);
		rl_replace_line(new_line, 0);
		rl_point = rl_end;
		g_free(new_line);
	}
	else
	{
		/* prepend "sudo " */
		new_line = g_strdup_printf(SUDO_PREFIX "%s", line);
		rl_replace_line(new_line, 0);
		rl_point = rl_end;
		g_free(new_line);
	}

	rl_redisplay();
	return 0;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_sudo_bang_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_sudo_bang_module_deactivate(BaconModule *module)
{
	(void)module;
}

static const gchar *
bacon_sudo_bang_module_get_name(BaconModule *module)
{
	(void)module;
	return "sudo_bang";
}

static const gchar *
bacon_sudo_bang_module_get_description(BaconModule *module)
{
	(void)module;
	return "Escape+Escape to toggle sudo prefix on current command";
}

/* ── BaconStartupShutdown ──────────────────────────────────────────── */

static void
bacon_sudo_bang_module_on_startup(BaconStartupShutdown *self,
                                 gpointer             shell)
{
	(void)self;
	(void)shell;

	/* bind Escape+Escape to toggle sudo */
	rl_bind_keyseq("\\e\\e", toggle_sudo_cb);
}

static void
bacon_sudo_bang_module_on_shutdown(BaconStartupShutdown *self,
                                  gpointer             shell)
{
	(void)self;
	(void)shell;

	/* unbind Escape+Escape on shutdown */
	rl_bind_keyseq("\\e\\e", (rl_command_func_t *)NULL);
}

static void
bacon_sudo_bang_module_startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_sudo_bang_module_on_startup;
	iface->on_shutdown = bacon_sudo_bang_module_on_shutdown;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_sudo_bang_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_sudo_bang_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_sudo_bang_module_class_init(BaconSudoBangModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_sudo_bang_module_finalize;

	module_class->activate        = bacon_sudo_bang_module_activate;
	module_class->deactivate      = bacon_sudo_bang_module_deactivate;
	module_class->get_name        = bacon_sudo_bang_module_get_name;
	module_class->get_description = bacon_sudo_bang_module_get_description;
}

static void
bacon_sudo_bang_module_init(BaconSudoBangModule *self)
{
	(void)self;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_SUDO_BANG_MODULE;
}

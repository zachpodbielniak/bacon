/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-direnv-module.c - Auto-load .envrc on directory change
 *
 * This module extends BaconModule and implements:
 *   - BaconDirectoryHook:  reacts to directory changes, loads .envrc
 *
 * On entering a directory containing .envrc, the file is sourced via
 * bacon_shell_source_file().  A hash table tracks which directories
 * have been loaded to prevent re-sourcing.  On leaving, a saved
 * snapshot of environment variables can be used to unload.
 */

#define BACON_COMPILATION
#include "bacon-direnv-module.h"
#include <interfaces/bacon-directory-hook.h>
#include <core/bacon-shell.h>
#include <core/bacon-environment.h>
#include <interfaces/bacon-startup-shutdown.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconDirenvModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;         /* weak ref */

	/* maps directory path -> strv snapshot of env before loading */
	GHashTable  *loaded_dirs;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_direnv_module_directory_hook_init(BaconDirectoryHookInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */
static void bacon_direnv_module_startup_init(BaconStartupShutdownInterface *iface);


G_DEFINE_FINAL_TYPE_WITH_CODE(BaconDirenvModule, bacon_direnv_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_DIRECTORY_HOOK,
	                      bacon_direnv_module_directory_hook_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_direnv_module_startup_init))

/* ── BaconStartupShutdown ──────────────────────────────────────────────
 *
 * This module dereferences self->shell, but the field was only ever set
 * to NULL: nothing handed the module a shell, so every shell-dependent
 * path silently did nothing.  on_startup() is where the shell is
 * offered, so capture it there.
 */

static void
bacon_direnv_module_on_startup(BaconStartupShutdown *iface, gpointer shell)
{
	BaconDirenvModule *self = BACON_DIRENV_MODULE(iface);

	self->shell = (shell != NULL) ? BACON_SHELL(shell) : NULL;
}

static void
bacon_direnv_module_on_shutdown(BaconStartupShutdown *iface, gpointer shell)
{
	BaconDirenvModule *self = BACON_DIRENV_MODULE(iface);

	(void)shell;
	self->shell = NULL;
}

static void
bacon_direnv_module_startup_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_direnv_module_on_startup;
	iface->on_shutdown = bacon_direnv_module_on_shutdown;
}


/* ── helpers ───────────────────────────────────────────────────────── */

static void
free_strv_value(gpointer data)
{
	g_strfreev((gchar **)data);
}

/*
 * snapshot_environ:
 *
 * Takes a snapshot of the current exported environment variables.
 */
static gchar **
snapshot_environ(BaconShell *shell)
{
	BaconEnvironment *env;

	env = bacon_shell_get_environment(shell);
	if (env == NULL)
		return NULL;

	return bacon_environment_get_environ(env);
}

/*
 * restore_environ:
 *
 * Restores environment variables from a snapshot by comparing
 * the current state with the saved state.
 */
static void
restore_environ(BaconShell *shell, gchar **snapshot)
{
	BaconEnvironment *env;
	gchar **current;
	GHashTable *snap_table;
	gchar **iter;

	if (snapshot == NULL || shell == NULL)
		return;

	env = bacon_shell_get_environment(shell);
	if (env == NULL)
		return;

	/* build a lookup table from the snapshot */
	snap_table = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
	for (iter = snapshot; *iter != NULL; iter++)
	{
		gchar **parts = g_strsplit(*iter, "=", 2);
		if (parts[0] != NULL)
		{
			g_hash_table_insert(snap_table,
			                    g_strdup(parts[0]),
			                    g_strdup(parts[1] ? parts[1] : ""));
		}
		g_strfreev(parts);
	}

	/* get current state and unset any vars that weren't in the snapshot */
	current = bacon_environment_get_environ(env);
	if (current != NULL)
	{
		for (iter = current; *iter != NULL; iter++)
		{
			gchar **parts = g_strsplit(*iter, "=", 2);
			if (parts[0] != NULL)
			{
				const gchar *snap_val;
				snap_val = g_hash_table_lookup(snap_table, parts[0]);
				if (snap_val == NULL)
				{
					/* variable was added by envrc, remove it */
					bacon_environment_unset(env, parts[0]);
				}
				else if (parts[1] != NULL && strcmp(parts[1], snap_val) != 0)
				{
					/* variable was modified, restore original */
					bacon_environment_set(env, parts[0], snap_val);
				}
			}
			g_strfreev(parts);
		}
		g_strfreev(current);
	}

	/* restore any vars in snapshot that are now missing */
	{
		GHashTableIter hi;
		gpointer key, value;

		g_hash_table_iter_init(&hi, snap_table);
		while (g_hash_table_iter_next(&hi, &key, &value))
		{
			if (bacon_environment_get(env, (const gchar *)key) == NULL)
				bacon_environment_set(env, (const gchar *)key, (const gchar *)value);
		}
	}

	g_hash_table_destroy(snap_table);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_direnv_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_direnv_module_deactivate(BaconModule *module)
{
	BaconDirenvModule *self = BACON_DIRENV_MODULE(module);

	self->shell = NULL;
	g_hash_table_remove_all(self->loaded_dirs);
}

static const gchar *
bacon_direnv_module_get_name(BaconModule *module)
{
	(void)module;
	return "direnv";
}

static const gchar *
bacon_direnv_module_get_description(BaconModule *module)
{
	(void)module;
	return "Auto-load .envrc files on directory change";
}

/* ── BaconDirectoryHook ─────────────────────────────────────────────── */

static void
bacon_direnv_module_on_directory_changed(BaconDirectoryHook *hook,
                                         const gchar       *old_path,
                                         const gchar       *new_path)
{
	BaconDirenvModule *self = BACON_DIRENV_MODULE(hook);
	gchar *envrc_path;
	gchar **old_snapshot;

	/* check if we're leaving a directory that had an envrc loaded */
	if (old_path != NULL && g_hash_table_contains(self->loaded_dirs, old_path))
	{
		old_snapshot = g_hash_table_lookup(self->loaded_dirs, old_path);
		if (old_snapshot != NULL && self->shell != NULL)
			restore_environ(self->shell, old_snapshot);
		g_hash_table_remove(self->loaded_dirs, old_path);
	}

	if (new_path == NULL || self->shell == NULL)
		return;

	/* check for .envrc in the new directory */
	envrc_path = g_build_filename(new_path, ".envrc", NULL);

	if (g_file_test(envrc_path, G_FILE_TEST_IS_REGULAR))
	{
		gchar **snap;
		GError *error = NULL;

		/* don't re-load if already loaded for this directory */
		if (!g_hash_table_contains(self->loaded_dirs, new_path))
		{
			/* take environment snapshot before sourcing */
			snap = snapshot_environ(self->shell);

			/* store snapshot (even if NULL) keyed by directory */
			g_hash_table_insert(self->loaded_dirs,
			                    g_strdup(new_path),
			                    snap);

			/* source the .envrc file */
			if (!bacon_shell_source_file(self->shell, envrc_path, &error))
			{
				g_warning("direnv: failed to source %s: %s",
				          envrc_path,
				          error ? error->message : "unknown error");
				g_clear_error(&error);
			}
		}
	}

	g_free(envrc_path);
}

static void
bacon_direnv_module_directory_hook_init(BaconDirectoryHookInterface *iface)
{
	iface->on_directory_changed = bacon_direnv_module_on_directory_changed;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_direnv_module_finalize(GObject *object)
{
	BaconDirenvModule *self = BACON_DIRENV_MODULE(object);

	g_hash_table_destroy(self->loaded_dirs);

	G_OBJECT_CLASS(bacon_direnv_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_direnv_module_class_init(BaconDirenvModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_direnv_module_finalize;

	module_class->activate        = bacon_direnv_module_activate;
	module_class->deactivate      = bacon_direnv_module_deactivate;
	module_class->get_name        = bacon_direnv_module_get_name;
	module_class->get_description = bacon_direnv_module_get_description;
}

static void
bacon_direnv_module_init(BaconDirenvModule *self)
{
	self->shell       = NULL;
	self->loaded_dirs = g_hash_table_new_full(g_str_hash, g_str_equal,
	                                          g_free, free_strv_value);
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_DIRENV_MODULE;
}

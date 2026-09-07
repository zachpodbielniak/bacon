/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-hash-command.c - hash builtin: manage command path cache
 *
 * hash          list all cached command paths
 * hash -r       clear the cache
 * hash NAME     look up NAME in PATH and cache the result
 */

#define BACON_COMPILATION
#include "bacon-hash-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <string.h>

struct _BaconHashCommand
{
	BaconCommand parent_instance;
	GHashTable *cache;
};

G_DEFINE_FINAL_TYPE(BaconHashCommand, bacon_hash_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_hash_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "hash";
}

static const gchar *
bacon_hash_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "hash [-r] [name ...]";
}

static const gchar *
bacon_hash_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Manage the command path hash table.";
}

/*
 * print_entry:
 *
 * GHFunc callback to print a single cache entry.
 */
static void
print_entry(gpointer key,
            gpointer value,
            gpointer user_data)
{
	(void)user_data;
	g_print("%s=%s\n", (const gchar *)key, (const gchar *)value);
}

static gint
bacon_hash_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	BaconHashCommand *self;
	BaconShell *bsh;
	gint i;

	self = BACON_HASH_COMMAND(cmd);
	bsh = (shell != NULL && BACON_IS_SHELL(shell))
	    ? BACON_SHELL(shell) : NULL;

	/* Parse options */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		const gchar *p;

		if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		}

		for (p = argv[i] + 1; *p != '\0'; p++) {
			switch (*p) {
			case 'r':
				if (bsh != NULL)
					bacon_shell_hash_clear(bsh);
				else
					g_hash_table_remove_all(self->cache);
				break;
			default:
				g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
				            "hash: -%c: invalid option", *p);
				return 1;
			}
		}
		i++;
	}

	if (i >= argc) {
		/* No arguments: list the cache */
		if (bsh != NULL) {
			if (bacon_shell_hash_size(bsh) == 0)
				return 0;
			bacon_shell_hash_foreach(bsh, print_entry, NULL);
			return 0;
		}
		if (g_hash_table_size(self->cache) == 0)
			return 0;
		g_hash_table_foreach(self->cache, print_entry, NULL);
		return 0;
	}

	/* Hash the specified names.  With a shell, search that shell's
	 * PATH (and remember in the table lookup already uses).  Without
	 * one — unit tests construct the command alone — keep the local
	 * cache and the process PATH. */
	for (; i < argc; i++) {
		gchar *path;

		if (bsh != NULL)
			path = bacon_shell_find_in_path(bsh, argv[i]);
		else
			path = g_find_program_in_path(argv[i]);

		if (path != NULL) {
			if (bsh == NULL)
				g_hash_table_replace(self->cache,
				                     g_strdup(argv[i]),
				                     path);
			else
				g_free(path);
		} else {
			g_set_error(error, BACON_ERROR, BACON_ERROR_NOT_FOUND,
			            "hash: %s: not found", argv[i]);
			return 1;
		}
	}

	return 0;
}

static void
bacon_hash_command_finalize(GObject *object)
{
	BaconHashCommand *self;

	self = BACON_HASH_COMMAND(object);
	g_hash_table_destroy(self->cache);

	G_OBJECT_CLASS(bacon_hash_command_parent_class)->finalize(object);
}

static void
bacon_hash_command_class_init(BaconHashCommandClass *klass)
{
	GObjectClass *object_class;
	BaconCommandClass *cmd_class;

	object_class = G_OBJECT_CLASS(klass);
	object_class->finalize = bacon_hash_command_finalize;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_hash_command_run;
	cmd_class->get_name  = bacon_hash_command_get_name;
	cmd_class->get_usage = bacon_hash_command_get_usage;
	cmd_class->get_help  = bacon_hash_command_get_help;
}

static void
bacon_hash_command_init(BaconHashCommand *self)
{
	self->cache = g_hash_table_new_full(g_str_hash, g_str_equal,
	                                    g_free, g_free);
}

BaconHashCommand *
bacon_hash_command_new(void)
{
	return g_object_new(BACON_TYPE_HASH_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-umask-command.c - umask builtin: set/display file creation mask
 *
 * Usage: umask [-S] [mode]
 *
 *   umask         — display current mask in octal
 *   umask -S      — display current mask in symbolic form
 *   umask 022     — set mask to 022
 */

#define BACON_COMPILATION
#include "bacon-umask-command.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

struct _BaconUmaskCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconUmaskCommand, bacon_umask_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_umask_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "umask";
}

static const gchar *
bacon_umask_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "umask [-S] [mode]";
}

static const gchar *
bacon_umask_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Display or set the file mode creation mask.";
}

static void
print_symbolic(mode_t mask)
{
	printf("u=%s%s%s,",
	       (mask & S_IRUSR) ? "" : "r",
	       (mask & S_IWUSR) ? "" : "w",
	       (mask & S_IXUSR) ? "" : "x");
	printf("g=%s%s%s,",
	       (mask & S_IRGRP) ? "" : "r",
	       (mask & S_IWGRP) ? "" : "w",
	       (mask & S_IXGRP) ? "" : "x");
	printf("o=%s%s%s\n",
	       (mask & S_IROTH) ? "" : "r",
	       (mask & S_IWOTH) ? "" : "w",
	       (mask & S_IXOTH) ? "" : "x");
}

static gint
bacon_umask_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell,
                        GError      **error)
{
	mode_t current_mask;
	gboolean symbolic = FALSE;

	(void)cmd;
	(void)shell;
	(void)error;

	if (argc >= 2 && g_strcmp0(argv[1], "-S") == 0) {
		symbolic = TRUE;
		argc--;
		argv++;
	}

	if (argc == 1) {
		/* Display current mask */
		current_mask = umask(0);
		umask(current_mask);

		if (symbolic) {
			print_symbolic(current_mask);
		} else {
			printf("%04o\n", (unsigned int)current_mask);
		}
		return 0;
	}

	/* Set mask */
	{
		gchar *endptr;
		gulong new_mask;

		new_mask = strtoul(argv[1], &endptr, 8);
		if (*endptr != '\0') {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "umask: %s: invalid octal number", argv[1]);
			return 1;
		}

		umask((mode_t)(new_mask & 0777));
	}

	return 0;
}

static void
bacon_umask_command_class_init(BaconUmaskCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_umask_command_run;
	cmd_class->get_name  = bacon_umask_command_get_name;
	cmd_class->get_usage = bacon_umask_command_get_usage;
	cmd_class->get_help  = bacon_umask_command_get_help;
}

static void
bacon_umask_command_init(BaconUmaskCommand *self)
{
	(void)self;
}

BaconUmaskCommand *
bacon_umask_command_new(void)
{
	return g_object_new(BACON_TYPE_UMASK_COMMAND, NULL);
}

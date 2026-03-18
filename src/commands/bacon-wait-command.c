/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-wait-command.c - wait builtin: wait for background jobs
 *
 * Usage: wait [pid ...]
 *
 * Without arguments, waits for all background jobs.
 * With PID arguments, waits for those specific processes.
 */

#define BACON_COMPILATION
#include "bacon-wait-command.h"
#include "../bacon-types.h"

#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

struct _BaconWaitCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconWaitCommand, bacon_wait_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_wait_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "wait";
}

static const gchar *
bacon_wait_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "wait [pid ...]";
}

static const gchar *
bacon_wait_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Wait for background jobs to complete.";
}

static gint
bacon_wait_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	gint i;
	gint last_status = 0;

	(void)cmd;
	(void)shell;
	(void)error;

	if (argc == 1) {
		/* Wait for all children */
		gint status;

		while (waitpid(-1, &status, 0) > 0) {
			if (WIFEXITED(status))
				last_status = WEXITSTATUS(status);
			else
				last_status = 128 + WTERMSIG(status);
		}
		return last_status;
	}

	/* Wait for specific PIDs */
	for (i = 1; i < argc; i++) {
		pid_t pid;
		gint status;
		gchar *endptr;

		pid = (pid_t)strtol(argv[i], &endptr, 10);
		if (*endptr != '\0') {
			g_printerr("wait: %s: not a pid\n", argv[i]);
			last_status = 1;
			continue;
		}

		if (waitpid(pid, &status, 0) < 0) {
			if (errno == ECHILD)
				g_printerr("wait: pid %d is not a child\n",
				           (int)pid);
			last_status = 127;
			continue;
		}

		if (WIFEXITED(status))
			last_status = WEXITSTATUS(status);
		else
			last_status = 128 + WTERMSIG(status);
	}

	return last_status;
}

static void
bacon_wait_command_class_init(BaconWaitCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_wait_command_run;
	cmd_class->get_name  = bacon_wait_command_get_name;
	cmd_class->get_usage = bacon_wait_command_get_usage;
	cmd_class->get_help  = bacon_wait_command_get_help;
}

static void
bacon_wait_command_init(BaconWaitCommand *self)
{
	(void)self;
}

BaconWaitCommand *
bacon_wait_command_new(void)
{
	return g_object_new(BACON_TYPE_WAIT_COMMAND, NULL);
}

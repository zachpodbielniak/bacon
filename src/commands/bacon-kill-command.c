/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-kill-command.c - kill builtin: send signals to jobs or processes
 *
 * Usage: kill [-SIGNAL] pid|%jobid ...
 *        kill -l
 */

#define BACON_COMPILATION
#include "bacon-kill-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-job-manager.h"

#include <errno.h>
#include <signal.h>

struct _BaconKillCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconKillCommand, bacon_kill_command, BACON_TYPE_COMMAND)

/* signal name -> number mapping */
typedef struct
{
	const gchar *name;
	gint         signum;
} SignalEntry;

static const SignalEntry signal_table[] = {
	{ "HUP",  SIGHUP  },
	{ "INT",  SIGINT  },
	{ "QUIT", SIGQUIT },
	{ "KILL", SIGKILL },
	{ "TERM", SIGTERM },
	{ "STOP", SIGSTOP },
	{ "CONT", SIGCONT },
	{ "USR1", SIGUSR1 },
	{ "USR2", SIGUSR2 },
	{ NULL,   0       }
};

static gint
parse_signal_name(const gchar *name)
{
	const SignalEntry *entry;
	gchar *upper;
	gint signum;

	/* try as a number first */
	if (g_ascii_isdigit(name[0])) {
		signum = (gint)g_ascii_strtoll(name, NULL, 10);
		if (signum > 0)
			return signum;
	}

	/* strip leading "SIG" if present */
	upper = g_ascii_strup(name, -1);
	if (g_str_has_prefix(upper, "SIG"))
		name = upper + 3;
	else
		name = upper;

	signum = -1;
	for (entry = signal_table; entry->name != NULL; entry++) {
		if (g_strcmp0(name, entry->name) == 0) {
			signum = entry->signum;
			break;
		}
	}

	g_free(upper);
	return signum;
}

static void
list_signals(void)
{
	const SignalEntry *entry;

	for (entry = signal_table; entry->name != NULL; entry++)
		g_print("%2d) SIG%-4s ", entry->signum, entry->name);
	g_print("\n");
}

static const gchar *
bacon_kill_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "kill";
}

static const gchar *
bacon_kill_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "kill [-SIGNAL] pid|%jobid ...\nkill -l";
}

static const gchar *
bacon_kill_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Send a signal to processes or jobs.  Default signal is TERM.";
}

static gint
bacon_kill_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	BaconJobManager *mgr;
	gint signum;
	gint i;
	gint ret;

	(void)cmd;
	(void)error;

	if (argc < 2) {
		g_printerr("kill: usage: kill [-SIGNAL] pid|%%jobid ...\n");
		return 1;
	}

	mgr = NULL;
	if (shell != NULL)
		mgr = bacon_shell_get_job_manager(BACON_SHELL(shell));

	signum = SIGTERM;
	i = 1;

	/* check for -l flag */
	if (g_strcmp0(argv[1], "-l") == 0) {
		list_signals();
		return 0;
	}

	/* check for -SIGNAL argument */
	if (argv[1][0] == '-' && !g_ascii_isdigit(argv[1][1])
	    && argv[1][1] != '%') {
		signum = parse_signal_name(argv[1] + 1);
		if (signum < 0) {
			g_printerr("kill: %s: invalid signal\n", argv[1] + 1);
			return 1;
		}
		i = 2;
	} else if (argv[1][0] == '-' && g_ascii_isdigit(argv[1][1])) {
		signum = (gint)g_ascii_strtoll(argv[1] + 1, NULL, 10);
		if (signum <= 0) {
			g_printerr("kill: %s: invalid signal\n", argv[1] + 1);
			return 1;
		}
		i = 2;
	}

	if (i >= argc) {
		g_printerr("kill: usage: kill [-SIGNAL] pid|%%jobid ...\n");
		return 1;
	}

	ret = 0;
	for (; i < argc; i++) {
		pid_t pid;

		if (argv[i][0] == '%') {
			/* job spec — look up PID from job manager */
			guint job_id;
			BaconJob *job;

			job_id = (guint)g_ascii_strtoull(argv[i] + 1, NULL, 10);

			if (mgr == NULL) {
				g_printerr("kill: %s: no job control\n", argv[i]);
				ret = 1;
				continue;
			}

			job = bacon_job_manager_get_job(mgr, job_id);
			if (job == NULL) {
				g_printerr("kill: %s: no such job\n", argv[i]);
				ret = 1;
				continue;
			}

			pid = job->pid;
			bacon_job_free(job);
		} else {
			/* plain PID */
			gchar *end;
			gint64 val;

			val = g_ascii_strtoll(argv[i], &end, 10);
			if (*end != '\0' || val == 0) {
				g_printerr("kill: %s: invalid pid\n", argv[i]);
				ret = 1;
				continue;
			}
			pid = (pid_t)val;
		}

		if (kill(pid, signum) != 0) {
			g_printerr("kill: (%d): %s\n", (int)pid,
			           g_strerror(errno));
			ret = 1;
		}
	}

	return ret;
}

static void
bacon_kill_command_class_init(BaconKillCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_kill_command_run;
	cmd_class->get_name  = bacon_kill_command_get_name;
	cmd_class->get_usage = bacon_kill_command_get_usage;
	cmd_class->get_help  = bacon_kill_command_get_help;
}

static void
bacon_kill_command_init(BaconKillCommand *self)
{
	(void)self;
}

BaconKillCommand *
bacon_kill_command_new(void)
{
	return g_object_new(BACON_TYPE_KILL_COMMAND, NULL);
}

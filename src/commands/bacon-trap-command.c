/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-trap-command.c - trap builtin: set signal handlers
 *
 * Usage: trap [-lp] [[action] signal ...]
 *
 *   trap 'command' SIGINT     — run command on SIGINT
 *   trap '' SIGINT            — ignore SIGINT
 *   trap - SIGINT             — reset to default
 *   trap -l                   — list signal names
 *   trap -p [signal ...]      — print trap commands
 *   trap                      — print all traps
 */

#define BACON_COMPILATION
#include "bacon-trap-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"
#include "../bacon-types.h"

#include <signal.h>
#include <string.h>
#include <stdio.h>

struct _BaconTrapCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconTrapCommand, bacon_trap_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_trap_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "trap";
}

static const gchar *
bacon_trap_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "trap [-lp] [[action] signal ...]";
}

static const gchar *
bacon_trap_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Set signal handlers for the shell.";
}

/* Signal name → number mapping */
typedef struct {
	const gchar *name;
	gint         signum;
} SigName;

static const SigName signal_names[] = {
	{ "HUP",    SIGHUP },
	{ "INT",    SIGINT },
	{ "QUIT",   SIGQUIT },
	{ "ILL",    SIGILL },
	{ "TRAP",   SIGTRAP },
	{ "ABRT",   SIGABRT },
	{ "BUS",    SIGBUS },
	{ "FPE",    SIGFPE },
	{ "KILL",   SIGKILL },
	{ "USR1",   SIGUSR1 },
	{ "SEGV",   SIGSEGV },
	{ "USR2",   SIGUSR2 },
	{ "PIPE",   SIGPIPE },
	{ "ALRM",   SIGALRM },
	{ "TERM",   SIGTERM },
	{ "CHLD",   SIGCHLD },
	{ "CONT",   SIGCONT },
	{ "STOP",   SIGSTOP },
	{ "TSTP",   SIGTSTP },
	{ "TTIN",   SIGTTIN },
	{ "TTOU",   SIGTTOU },
	{ "URG",    SIGURG },
	{ "XCPU",   SIGXCPU },
	{ "XFSZ",   SIGXFSZ },
	{ "VTALRM", SIGVTALRM },
	{ "PROF",   SIGPROF },
	{ "WINCH",  SIGWINCH },
	{ "IO",     SIGIO },
	{ "SYS",    SIGSYS },
	{ NULL, 0 }
};

static gint
signal_from_name(const gchar *name)
{
	const SigName *sn;
	gchar *upper;
	const gchar *lookup;
	glong val;
	gchar *endptr;

	/* Try as a number first */
	val = strtol(name, &endptr, 10);
	if (*endptr == '\0' && val > 0 && val < 64)
		return (gint)val;

	/* Strip optional SIG prefix */
	upper = g_ascii_strup(name, -1);
	lookup = upper;
	if (g_str_has_prefix(lookup, "SIG"))
		lookup += 3;

	/* Special: EXIT = 0 */
	if (g_strcmp0(lookup, "EXIT") == 0) {
		g_free(upper);
		return 0;
	}

	for (sn = signal_names; sn->name != NULL; sn++) {
		if (g_strcmp0(lookup, sn->name) == 0) {
			g_free(upper);
			return sn->signum;
		}
	}

	g_free(upper);
	return -1;
}

/* Per-shell trap storage — static for now (single shell instance) */
#define MAX_SIGNALS (64)
static gchar *trap_actions[MAX_SIGNALS];
static BaconShell *trap_shell = NULL;

static void
trap_handler(int signum)
{
	if (signum >= 0 && signum < MAX_SIGNALS &&
	    trap_actions[signum] != NULL && trap_shell != NULL)
	{
		bacon_shell_run_script(trap_shell, trap_actions[signum]);
	}
}

static gint
bacon_trap_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	gint i;

	(void)cmd;
	(void)error;

	trap_shell = BACON_SHELL(shell);

	/* No args: print all traps */
	if (argc == 1) {
		for (i = 0; i < MAX_SIGNALS; i++) {
			if (trap_actions[i] != NULL)
				printf("trap -- '%s' %d\n", trap_actions[i], i);
		}
		return 0;
	}

	/* -l: list signal names */
	if (g_strcmp0(argv[1], "-l") == 0) {
		const SigName *sn;

		for (sn = signal_names; sn->name != NULL; sn++)
			printf("%2d) SIG%s\n", sn->signum, sn->name);
		return 0;
	}

	/* -p: print traps for specified signals */
	if (g_strcmp0(argv[1], "-p") == 0) {
		if (argc == 2) {
			/* print all */
			for (i = 0; i < MAX_SIGNALS; i++) {
				if (trap_actions[i] != NULL)
					printf("trap -- '%s' %d\n", trap_actions[i], i);
			}
		} else {
			for (i = 2; i < argc; i++) {
				gint sig;

				sig = signal_from_name(argv[i]);
				if (sig >= 0 && sig < MAX_SIGNALS &&
				    trap_actions[sig] != NULL)
				{
					printf("trap -- '%s' %d\n", trap_actions[sig], sig);
				}
			}
		}
		return 0;
	}

	/* Need at least action + signal */
	if (argc < 3) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "trap: usage: trap action signal ...");
		return 1;
	}

	/* Set traps: argv[1] is action, argv[2..] are signals */
	for (i = 2; i < argc; i++) {
		gint sig;
		struct sigaction sa;

		sig = signal_from_name(argv[i]);
		if (sig < 0 || sig >= MAX_SIGNALS) {
			g_printerr("trap: %s: invalid signal specification\n",
			           argv[i]);
			continue;
		}

		g_free(trap_actions[sig]);

		if (g_strcmp0(argv[1], "-") == 0) {
			/* Reset to default */
			trap_actions[sig] = NULL;
			memset(&sa, 0, sizeof(sa));
			sa.sa_handler = SIG_DFL;
			sigaction(sig, &sa, NULL);
		} else if (argv[1][0] == '\0') {
			/* Ignore signal */
			trap_actions[sig] = g_strdup("");
			memset(&sa, 0, sizeof(sa));
			sa.sa_handler = SIG_IGN;
			sigaction(sig, &sa, NULL);
		} else {
			/* Set handler */
			trap_actions[sig] = g_strdup(argv[1]);
			if (sig > 0) {
				memset(&sa, 0, sizeof(sa));
				sa.sa_handler = trap_handler;
				sa.sa_flags = SA_RESTART;
				sigaction(sig, &sa, NULL);
			}
		}
	}

	return 0;
}


const gchar *
bacon_trap_command_get_exit_action(void)
{
	return trap_actions[0];
}

void
bacon_trap_command_clear_exit_action(void)
{
	g_free(trap_actions[0]);
	trap_actions[0] = NULL;
}

static void
bacon_trap_command_class_init(BaconTrapCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_trap_command_run;
	cmd_class->get_name  = bacon_trap_command_get_name;
	cmd_class->get_usage = bacon_trap_command_get_usage;
	cmd_class->get_help  = bacon_trap_command_get_help;
}

static void
bacon_trap_command_init(BaconTrapCommand *self)
{
	(void)self;
}

BaconTrapCommand *
bacon_trap_command_new(void)
{
	return g_object_new(BACON_TYPE_TRAP_COMMAND, NULL);
}

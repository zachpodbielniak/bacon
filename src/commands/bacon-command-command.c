/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command-command.c - command builtin: run command bypassing aliases/functions
 *
 * Supports:
 *   command CMD ARGS...   run CMD from PATH, skipping aliases and functions
 *   command -v CMD        print the path that would be used (like which)
 *   command -V CMD        verbose description of CMD
 */

#define BACON_COMPILATION
#include "bacon-command-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>

extern char **environ;

/*
 * Resolve @name on the shell PATH when a shell is present, otherwise
 * the process PATH (unit tests construct the builtin alone).
 */
static gchar *
resolve_command_path(gpointer shell_ptr, const gchar *name)
{
	if (shell_ptr != NULL && BACON_IS_SHELL(shell_ptr))
		return bacon_shell_find_in_path(BACON_SHELL(shell_ptr), name);
	return g_find_program_in_path(name);
}

static void
exec_with_shell_env(gpointer shell_ptr, const gchar *path, gchar **argv)
{
	gchar **envp;

	envp = NULL;
	if (shell_ptr != NULL && BACON_IS_SHELL(shell_ptr))
		envp = bacon_environment_get_environ(
		    bacon_shell_get_environment(BACON_SHELL(shell_ptr)));

	if (path != NULL && strchr(path, '/') != NULL)
		execve(path, argv, envp != NULL ? envp : environ);
	execvp(argv[0], argv);
}

struct _BaconCommandCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconCommandCommand, bacon_command_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_command_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "command";
}

static const gchar *
bacon_command_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "command [-vV] command [arguments ...]";
}

static const gchar *
bacon_command_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Run a command bypassing shell functions and aliases.";
}

static gint
bacon_command_command_run(BaconCommand  *cmd,
                          gint          argc,
                          gchar       **argv,
                          gpointer      shell_ptr,
                          GError      **error)
{
	gboolean show_path = FALSE;
	gboolean verbose = FALSE;
	gint i;
	gchar *path;
	pid_t pid;
	gint status;

	(void)cmd;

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
			case 'v':
				show_path = TRUE;
				break;
			case 'V':
				verbose = TRUE;
				break;
			default:
				g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
				            "command: -%c: invalid option", *p);
				return 2;
			}
		}
		i++;
	}

	if (i >= argc) {
		/* No command specified; nothing to do */
		return 0;
	}

	/* command -v / -V: just locate the command */
	if (show_path || verbose) {
		gint ret = 0;
		gint j;

		for (j = i; j < argc; j++) {
			/*
			 * A builtin is a valid target for `command`, and
			 * `command -v` must say so.  This used to consult
			 * $PATH only, so `command -v cd` reported nothing
			 * even though `command cd` is supposed to run the
			 * builtin.
			 */
			if (shell_ptr != NULL && BACON_IS_SHELL(shell_ptr) &&
			    bacon_shell_get_builtin(BACON_SHELL(shell_ptr),
			                            argv[j]) != NULL) {
				if (verbose)
					g_print("%s is a shell builtin\n", argv[j]);
				else
					g_print("%s\n", argv[j]);
				continue;
			}

			path = resolve_command_path(shell_ptr, argv[j]);
			if (path != NULL) {
				if (verbose)
					g_print("%s is %s\n", argv[j], path);
				else
					g_print("%s\n", path);
				g_free(path);
			} else {
				if (verbose)
					g_print("%s: not found\n", argv[j]);
				ret = 1;
			}
		}
		return ret;
	}

	/*
	 * Run a builtin if that is what the name refers to.
	 *
	 * `command` exists to bypass functions and aliases, not builtins:
	 * bash runs `command cd /tmp` as the cd builtin.  This resolved
	 * through $PATH only, so `command cd` either ran /usr/bin/cd (which
	 * cannot change the shell's directory) or failed outright.
	 */
	if (shell_ptr != NULL && BACON_IS_SHELL(shell_ptr)) {
		BaconCommand *builtin;

		builtin = bacon_shell_get_builtin(BACON_SHELL(shell_ptr),
		                                  argv[i]);
		if (builtin != NULL)
			return bacon_command_run(builtin, argc - i, &argv[i],
			                         shell_ptr, error);
	}

	/* Resolve command on the shell PATH, not the process PATH. */
	path = resolve_command_path(shell_ptr, argv[i]);
	if (path == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_NOT_FOUND,
		            "command: %s: not found", argv[i]);
		return 127;
	}

	/* Fork and exec */
	pid = fork();
	if (pid < 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "command: fork: %s", g_strerror(errno));
		g_free(path);
		return 1;
	}

	if (pid == 0) {
		exec_with_shell_env(shell_ptr, path, &argv[i]);
		_exit(errno == ENOENT ? 127 : 126);
	}

	/* Parent: wait for child */
	g_free(path);
	if (waitpid(pid, &status, 0) < 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "command: waitpid: %s", g_strerror(errno));
		return 1;
	}

	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);

	return 1;
}

static void
bacon_command_command_class_init(BaconCommandCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_command_command_run;
	cmd_class->get_name  = bacon_command_command_get_name;
	cmd_class->get_usage = bacon_command_command_get_usage;
	cmd_class->get_help  = bacon_command_command_get_help;
}

static void
bacon_command_command_init(BaconCommandCommand *self)
{
	(void)self;
}

BaconCommandCommand *
bacon_command_command_new(void)
{
	return g_object_new(BACON_TYPE_COMMAND_COMMAND, NULL);
}

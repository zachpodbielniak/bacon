/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-exec-command.c - exec builtin: replace the shell process
 *
 * exec CMD ARGS...   replace the shell with CMD
 * exec               with no args, just return 0 (for redirect-only exec)
 */

#define BACON_COMPILATION
#include "bacon-exec-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <unistd.h>
#include <errno.h>
#include <string.h>

extern char **environ;

struct _BaconExecCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconExecCommand, bacon_exec_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_exec_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "exec";
}

static const gchar *
bacon_exec_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "exec [command [arguments ...]]";
}

static const gchar *
bacon_exec_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Replace the shell with the given command.";
}

static gint
bacon_exec_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	gchar *path;
	gchar **envp;

	(void)cmd;

	if (argc < 2) {
		/*
		 * exec with no arguments: in a real shell this would apply
		 * redirections to the shell itself.  For now, just succeed.
		 */
		return 0;
	}

	path = NULL;
	envp = NULL;
	if (shell != NULL && BACON_IS_SHELL(shell)) {
		path = bacon_shell_find_in_path(BACON_SHELL(shell), argv[1]);
		envp = bacon_environment_get_environ(
		    bacon_shell_get_environment(BACON_SHELL(shell)));
	} else {
		path = g_find_program_in_path(argv[1]);
	}

	if (path != NULL && strchr(path, '/') != NULL)
		execve(path, &argv[1], envp != NULL ? envp : environ);
	execvp(argv[1], &argv[1]);

	g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
	            "exec: %s: %s", argv[1], g_strerror(errno));
	g_free(path);
	g_strfreev(envp);

	return (errno == ENOENT) ? 127 : 126;
}

static void
bacon_exec_command_class_init(BaconExecCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_exec_command_run;
	cmd_class->get_name  = bacon_exec_command_get_name;
	cmd_class->get_usage = bacon_exec_command_get_usage;
	cmd_class->get_help  = bacon_exec_command_get_help;
}

static void
bacon_exec_command_init(BaconExecCommand *self)
{
	(void)self;
}

BaconExecCommand *
bacon_exec_command_new(void)
{
	return g_object_new(BACON_TYPE_EXEC_COMMAND, NULL);
}

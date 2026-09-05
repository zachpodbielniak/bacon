/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pushd-command.c - pushd/popd/dirs builtin: directory stack management
 *
 * This single command handles pushd, popd, and dirs by inspecting argv[0].
 *
 * pushd DIR  - push current dir onto stack, cd to DIR
 * pushd      - swap top two directories
 * pushd +N   - rotate stack so Nth entry is on top
 * popd       - pop top directory and cd there
 * dirs       - list the directory stack
 */

#define BACON_COMPILATION
#include "bacon-pushd-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <unistd.h>
#include <string.h>
#include <errno.h>

struct _BaconPushdCommand
{
	BaconCommand parent_instance;
	GPtrArray *dir_stack;
};

G_DEFINE_FINAL_TYPE(BaconPushdCommand, bacon_pushd_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_pushd_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "pushd";
}

static const gchar *
bacon_pushd_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "pushd [dir | +N] / popd / dirs";
}

static const gchar *
bacon_pushd_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Manage the directory stack (pushd, popd, dirs).";
}

/*
 * get_current_pwd:
 *
 * Returns the current working directory from the environment, falling
 * back to getcwd() if $PWD is not set.  The caller must free the result.
 */
static gchar *
get_current_pwd(BaconEnvironment *env)
{
	const gchar *pwd;

	pwd = (env != NULL) ? bacon_environment_get(env, "PWD") : NULL;
	if (pwd != NULL)
		return g_strdup(pwd);
	return g_get_current_dir();
}

/*
 * change_directory:
 *
 * Changes to @path, updating $OLDPWD and $PWD in the environment.
 * Returns 0 on success, 1 on failure (with @error set).
 */
static gint
change_directory(const gchar       *path,
                 BaconEnvironment  *env,
                 BaconShell        *shell,
                 GError           **error)
{
	gchar *old_cwd;
	gchar *new_cwd;

	if (chdir(path) != 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "pushd: %s: %s", path, g_strerror(errno));
		return 1;
	}

	old_cwd = get_current_pwd(env);
	new_cwd = g_get_current_dir();

	if (env != NULL) {
		bacon_environment_set(env, "OLDPWD", old_cwd);
		bacon_environment_set(env, "PWD", new_cwd);
	}

	/* Same as cd: a chdir() is invisible to BaconDirectoryHook modules
	 * unless we announce it. */
	if (shell != NULL)
		bacon_shell_notify_directory_changed(shell, old_cwd, new_cwd);

	g_free(old_cwd);
	g_free(new_cwd);
	return 0;
}

/*
 * print_stack:
 *
 * Prints the directory stack with the current directory at the front.
 */
static void
print_stack(BaconPushdCommand *self,
            BaconEnvironment  *env)
{
	gchar *cwd;
	guint i;

	cwd = get_current_pwd(env);
	g_print("%s", cwd);
	g_free(cwd);

	for (i = 0; i < self->dir_stack->len; i++)
		g_print(" %s", (const gchar *)g_ptr_array_index(self->dir_stack, i));

	g_print("\n");
}

static gint
handle_pushd(BaconPushdCommand  *self,
             gint                argc,
             gchar             **argv,
             BaconEnvironment   *env,
             BaconShell         *shell,
             GError            **error)
{
	gchar *cwd;
	gint ret;

	if (argc < 2) {
		/* pushd with no args: swap top two */
		gchar *top;

		if (self->dir_stack->len == 0) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "pushd: no other directory");
			return 1;
		}

		top = g_strdup(g_ptr_array_index(self->dir_stack, 0));
		cwd = get_current_pwd(env);

		g_free(g_ptr_array_index(self->dir_stack, 0));
		g_ptr_array_index(self->dir_stack, 0) = cwd;

		ret = change_directory(top, env, shell, error);
		g_free(top);
		if (ret != 0)
			return ret;

		print_stack(self, env);
		return 0;
	}

	/* pushd +N: rotate */
	if (argv[1][0] == '+' && argv[1][1] >= '0' && argv[1][1] <= '9') {
		glong n;
		gchar *endptr;
		guint total;
		gchar *target;

		n = strtol(argv[1] + 1, &endptr, 10);
		if (*endptr != '\0') {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "pushd: %s: invalid argument", argv[1]);
			return 1;
		}

		/* Total stack size includes current dir */
		total = self->dir_stack->len + 1;
		if (n < 0 || (guint)n >= total) {
			g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
			            "pushd: %s: directory stack index out of range",
			            argv[1]);
			return 1;
		}

		if (n == 0) {
			print_stack(self, env);
			return 0;
		}

		/* Get the Nth entry (0 is cwd, 1.. are stack entries) */
		target = g_strdup(g_ptr_array_index(self->dir_stack, (guint)n - 1));

		/* Rotate: remove the target, push current dir at that position */
		cwd = get_current_pwd(env);
		/* remove_index triggers the free_func, no manual g_free needed */
		g_ptr_array_remove_index(self->dir_stack, (guint)n - 1);
		g_ptr_array_insert(self->dir_stack, 0, cwd);

		ret = change_directory(target, env, shell, error);
		g_free(target);
		if (ret != 0)
			return ret;

		print_stack(self, env);
		return 0;
	}

	/* pushd DIR: push current dir and cd to DIR */
	cwd = get_current_pwd(env);

	ret = change_directory(argv[1], env, shell, error);
	if (ret != 0) {
		g_free(cwd);
		return ret;
	}

	g_ptr_array_insert(self->dir_stack, 0, cwd);
	print_stack(self, env);
	return 0;
}

static gint
handle_popd(BaconPushdCommand  *self,
            BaconEnvironment   *env,
            BaconShell         *shell,
            GError            **error)
{
	gchar *top;
	gint ret;

	if (self->dir_stack->len == 0) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "popd: directory stack empty");
		return 1;
	}

	top = g_strdup(g_ptr_array_index(self->dir_stack, 0));
	/* remove_index triggers the free_func, no manual g_free needed */
	g_ptr_array_remove_index(self->dir_stack, 0);

	ret = change_directory(top, env, shell, error);
	g_free(top);
	if (ret != 0)
		return ret;

	print_stack(self, env);
	return 0;
}

static gint
handle_dirs(BaconPushdCommand *self,
            BaconEnvironment  *env)
{
	print_stack(self, env);
	return 0;
}

static gint
bacon_pushd_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell_ptr,
                        GError      **error)
{
	BaconPushdCommand *self;
	BaconShell *shell;
	BaconEnvironment *env;
	const gchar *name;

	self = BACON_PUSHD_COMMAND(cmd);
	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	/* Determine which subcommand based on argv[0] */
	name = (argc > 0 && argv[0] != NULL) ? argv[0] : "pushd";

	if (g_strcmp0(name, "popd") == 0)
		return handle_popd(self, env, shell, error);
	else if (g_strcmp0(name, "dirs") == 0)
		return handle_dirs(self, env);
	else
		return handle_pushd(self, argc, argv, env, shell, error);
}

static void
bacon_pushd_command_finalize(GObject *object)
{
	BaconPushdCommand *self;

	self = BACON_PUSHD_COMMAND(object);
	g_ptr_array_free(self->dir_stack, TRUE);

	G_OBJECT_CLASS(bacon_pushd_command_parent_class)->finalize(object);
}

static void
bacon_pushd_command_class_init(BaconPushdCommandClass *klass)
{
	GObjectClass *object_class;
	BaconCommandClass *cmd_class;

	object_class = G_OBJECT_CLASS(klass);
	object_class->finalize = bacon_pushd_command_finalize;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_pushd_command_run;
	cmd_class->get_name  = bacon_pushd_command_get_name;
	cmd_class->get_usage = bacon_pushd_command_get_usage;
	cmd_class->get_help  = bacon_pushd_command_get_help;
}

static void
bacon_pushd_command_init(BaconPushdCommand *self)
{
	self->dir_stack = g_ptr_array_new_with_free_func(g_free);
}

BaconPushdCommand *
bacon_pushd_command_new(void)
{
	return g_object_new(BACON_TYPE_PUSHD_COMMAND, NULL);
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-sandbox-module.c - Sandboxed command execution via Linux namespaces
 *
 * This module implements BaconCommandInterceptor and BaconCompletionProvider
 * to provide a `sandbox` builtin that runs commands in an isolated Linux
 * namespace.  By default, new mount, PID, UTS, network, and user namespaces
 * are created.  Options allow network access, bind-mounting specific paths,
 * and setting execution timeouts.
 *
 * If unprivileged user namespaces are not available, a warning is printed
 * and the command runs without sandboxing.
 */

#define _GNU_SOURCE
#define BACON_COMPILATION
#include "bacon-sandbox-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <linux/sched.h>
#include <fcntl.h>

/* ── bind mount entry ──────────────────────────────────────────────── */

typedef struct _BindMount BindMount;

struct _BindMount
{
	gchar    *path;
	gboolean  read_only;
};

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconSandboxModule
{
	BaconModule  parent_instance;

	gboolean     userns_available;  /* cached check result */
	gboolean     checked_userns;
};

/* stack size for clone() child */
#define CHILD_STACK_SIZE (1024 * 1024)

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_sandbox_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_sandbox_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconSandboxModule, bacon_sandbox_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          bacon_sandbox_module_command_interceptor_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_sandbox_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * check_userns_available:
 *
 * Checks whether unprivileged user namespaces are enabled by reading
 * /proc/sys/kernel/unprivileged_userns_clone.  Returns TRUE if the
 * file is absent (most distros) or contains "1".
 */
static gboolean
check_userns_available(void)
{
	gchar *contents = NULL;
	gboolean available;

	if (!g_file_get_contents("/proc/sys/kernel/unprivileged_userns_clone",
	                         &contents, NULL, NULL))
	{
		/* file doesn't exist — assume user namespaces are available
		 * (many kernels don't have this sysctl) */
		return TRUE;
	}

	g_strstrip(contents);
	available = (strcmp(contents, "1") == 0);
	g_free(contents);
	return available;
}

static void
bind_mount_free(BindMount *bm)
{
	if (bm == NULL)
		return;
	g_free(bm->path);
	g_free(bm);
}

/*
 * write_id_map:
 *
 * Writes a single-line UID or GID map for the child process.
 * Maps the current user's ID to 0 inside the namespace.
 */
static gboolean
write_id_map(pid_t child_pid, const gchar *map_file, uid_t outer_id)
{
	gchar *path;
	gchar *content;
	int fd;
	ssize_t written;
	size_t len;

	path = g_strdup_printf("/proc/%d/%s", (int)child_pid, map_file);
	content = g_strdup_printf("0 %u 1\n", (unsigned)outer_id);
	len = strlen(content);

	fd = open(path, O_WRONLY);
	if (fd < 0)
	{
		g_printerr("sandbox: failed to open %s: %s\n",
		           path, g_strerror(errno));
		g_free(path);
		g_free(content);
		return FALSE;
	}

	written = write(fd, content, len);
	close(fd);

	if (written < 0 || (size_t)written != len)
	{
		g_printerr("sandbox: failed to write %s: %s\n",
		           path, g_strerror(errno));
		g_free(path);
		g_free(content);
		return FALSE;
	}

	g_free(path);
	g_free(content);
	return TRUE;
}

/*
 * write_setgroups_deny:
 *
 * Writes "deny" to /proc/PID/setgroups, which is required before
 * writing gid_map on many kernels.
 */
static gboolean
write_setgroups_deny(pid_t child_pid)
{
	gchar *path;
	int fd;
	ssize_t written;

	path = g_strdup_printf("/proc/%d/setgroups", (int)child_pid);
	fd = open(path, O_WRONLY);
	if (fd < 0)
	{
		/* not fatal — some kernels don't require this */
		g_free(path);
		return TRUE;
	}

	written = write(fd, "deny\n", 5);
	close(fd);
	g_free(path);

	return (written == 5);
}

/* ── child process payload ─────────────────────────────────────────── */

typedef struct _ChildArgs ChildArgs;

struct _ChildArgs
{
	gchar    **exec_argv;     /* NULL-terminated argv for execvp */
	GPtrArray *bind_mounts;   /* array of BindMount* */
	int        sync_pipe[2];  /* parent writes after uid/gid map setup */
};

/*
 * child_complain:
 *
 * The child has only the thread that forked, and a lock of GLib or stdio that
 * another one held is never released in it: no g_printerr(), no g_strerror().
 */
static void
child_complain(const char *what, const char *subject)
{
	struct iovec parts[5];
	const char *why;

	switch (errno) {
	case ENOENT: why = ": not found\n"; break;
	case EACCES:
	case EPERM:  why = ": permission denied\n"; break;
	default:     why = "\n"; break;
	}
	parts[0].iov_base = (void *)"sandbox: ";
	parts[1].iov_base = (void *)what;
	parts[2].iov_base = (void *)": ";
	parts[3].iov_base = (void *)subject;
	parts[4].iov_base = (void *)why;
	parts[0].iov_len = 9;
	parts[1].iov_len = strlen(what);
	parts[2].iov_len = 2;
	parts[3].iov_len = strlen(subject);
	parts[4].iov_len = strlen(why);
	(void)!writev(STDERR_FILENO, parts, 5);
}

static int
sandbox_child_func(void *arg)
{
	ChildArgs *ca = arg;
	char buf;
	guint i;

	/* wait for parent to set up uid/gid maps */
	close(ca->sync_pipe[1]);
	if (read(ca->sync_pipe[0], &buf, 1) < 0)
	{
		/* read error — proceed anyway */
	}
	close(ca->sync_pipe[0]);

	/* make all mounts private so our changes don't propagate */
	if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0)
	{
		child_complain("failed to make private", "/");
		_exit(126);
	}

	/* mount a new tmpfs as a working root overlay */
	if (mount("tmpfs", "/tmp", "tmpfs", 0, "size=256m") != 0)
	{
		/* non-fatal, /tmp may already be suitable */
	}

	/* process bind mounts */
	if (ca->bind_mounts != NULL)
	{
		for (i = 0; i < ca->bind_mounts->len; i++)
		{
			BindMount *bm = g_ptr_array_index(ca->bind_mounts, i);
			unsigned long flags;

			flags = MS_BIND | MS_REC;
			if (mount(bm->path, bm->path, NULL, flags, NULL) != 0)
			{
				child_complain("bind mount failed", bm->path);
				continue;
			}

			if (bm->read_only)
			{
				/* remount read-only */
				if (mount(NULL, bm->path, NULL,
				          MS_REMOUNT | MS_BIND | MS_RDONLY | MS_REC,
				          NULL) != 0)
				{
					child_complain("remount ro failed", bm->path);
				}
			}
		}
	}

	/* set a distinct hostname to make it obvious we're sandboxed */
	sethostname("sandbox", 7);

	/* exec the command */
	execvp(ca->exec_argv[0], ca->exec_argv);

	/* exec failed */
	child_complain("exec failed", ca->exec_argv[0]);
	_exit(127);
}

/* ── timeout handling ──────────────────────────────────────────────── */

static volatile sig_atomic_t child_timed_out = 0;

static void
alarm_handler(int signum)
{
	(void)signum;
	child_timed_out = 1;
}

/*
 * wait_for_child:
 *
 * Waits for child_pid, optionally with a timeout in seconds.
 * Returns the child's exit code (0-255) or 124 on timeout.
 */
static gint
wait_for_child(pid_t child_pid, gint timeout_secs)
{
	int status;
	pid_t ret;
	struct sigaction sa;
	struct sigaction old_sa;

	child_timed_out = 0;

	if (timeout_secs > 0)
	{
		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = alarm_handler;
		sigemptyset(&sa.sa_mask);
		sa.sa_flags = 0;  /* no SA_RESTART — we want waitpid interrupted */
		sigaction(SIGALRM, &sa, &old_sa);
		alarm((unsigned int)timeout_secs);
	}

	ret = waitpid(child_pid, &status, 0);

	if (timeout_secs > 0)
	{
		alarm(0);
		sigaction(SIGALRM, &old_sa, NULL);
	}

	if (ret < 0 && child_timed_out)
	{
		/* timed out — kill the child */
		kill(child_pid, SIGKILL);
		waitpid(child_pid, &status, 0);
		g_printerr("sandbox: command timed out after %d seconds\n",
		           timeout_secs);
		return 124;
	}

	if (ret < 0)
	{
		g_printerr("sandbox: waitpid failed: %s\n", g_strerror(errno));
		return 126;
	}

	if (WIFEXITED(status))
		return WEXITSTATUS(status);

	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);

	return 1;
}

/*
 * run_sandboxed:
 *
 * Spawns the command in a new set of namespaces using clone().
 * The parent sets up uid/gid mappings and waits for the child.
 */
static gint
run_sandboxed(gchar    **exec_argv,
              GPtrArray *bind_mounts,
              gboolean   allow_net,
              gint       timeout_secs)
{
	ChildArgs ca;
	char *stack;
	char *stack_top;
	int clone_flags;
	pid_t child_pid;
	uid_t uid;
	gid_t gid;

	ca.exec_argv   = exec_argv;
	ca.bind_mounts = bind_mounts;

	if (pipe(ca.sync_pipe) != 0)
	{
		g_printerr("sandbox: pipe() failed: %s\n", g_strerror(errno));
		return 126;
	}

	stack = g_malloc(CHILD_STACK_SIZE);
	stack_top = stack + CHILD_STACK_SIZE;

	clone_flags = CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWUSER | SIGCHLD;
	if (!allow_net)
		clone_flags |= CLONE_NEWNET;

	uid = getuid();
	gid = getgid();

	child_pid = clone(sandbox_child_func, stack_top, clone_flags, &ca);
	if (child_pid < 0)
	{
		g_printerr("sandbox: clone() failed: %s\n", g_strerror(errno));
		close(ca.sync_pipe[0]);
		close(ca.sync_pipe[1]);
		g_free(stack);
		return 126;
	}

	/* parent: set up uid/gid mappings before the child proceeds */
	close(ca.sync_pipe[0]);

	write_setgroups_deny(child_pid);
	write_id_map(child_pid, "uid_map", uid);
	write_id_map(child_pid, "gid_map", gid);

	/* signal the child to proceed */
	close(ca.sync_pipe[1]);

	gint exit_code = wait_for_child(child_pid, timeout_secs);

	g_free(stack);
	return exit_code;
}

/*
 * run_unsandboxed:
 *
 * Fallback when namespaces are not available.  Runs the command
 * directly with fork/exec and optional timeout.
 */
static gint
run_unsandboxed(gchar **exec_argv, gint timeout_secs)
{
	pid_t child_pid;

	child_pid = fork();
	if (child_pid < 0)
	{
		g_printerr("sandbox: fork() failed: %s\n", g_strerror(errno));
		return 126;
	}

	if (child_pid == 0)
	{
		execvp(exec_argv[0], exec_argv);
		child_complain("exec failed", exec_argv[0]);
		_exit(127);
	}

	return wait_for_child(child_pid, timeout_secs);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_sandbox_module_activate(BaconModule *module)
{
	BaconSandboxModule *self = BACON_SANDBOX_MODULE(module);

	if (!self->checked_userns)
	{
		self->userns_available = check_userns_available();
		self->checked_userns = TRUE;
	}

	return TRUE;
}

static void
bacon_sandbox_module_deactivate(BaconModule *module)
{
	(void)module;
}

static const gchar *
bacon_sandbox_module_get_name(BaconModule *module)
{
	(void)module;
	return "sandbox";
}

static const gchar *
bacon_sandbox_module_get_description(BaconModule *module)
{
	(void)module;
	return "Sandboxed command execution using Linux namespaces";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_sandbox_module_intercept_command(BaconCommandInterceptor *interceptor,
                                       gpointer                pipeline,
                                       gint                   *exit_code)
{
	BaconSandboxModule *self = BACON_SANDBOX_MODULE(interceptor);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	gboolean allow_net;
	gint timeout_secs;
	GPtrArray *bind_mounts;
	GPtrArray *exec_args;
	gchar **exec_argv;
	guint i;
	guint cmd_start;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "sandbox") != 0)
		return FALSE;

	/* sandbox --help / sandbox -h */
	if (argv->len >= 2)
	{
		const gchar *arg1 = g_ptr_array_index(argv, 1);

		if (strcmp(arg1, "--help") == 0 || strcmp(arg1, "-h") == 0)
		{
			g_print("sandbox - run commands in an isolated Linux namespace\n"
			        "\n"
			        "Usage:\n"
			        "  sandbox COMMAND [args...]               Run in restricted namespace\n"
			        "  sandbox --net COMMAND [args...]          Allow network access\n"
			        "  sandbox --fs-ro PATH COMMAND [args...]   Bind mount PATH read-only\n"
			        "  sandbox --fs-rw PATH COMMAND [args...]   Bind mount PATH read-write\n"
			        "  sandbox --timeout SECS COMMAND [args...] Kill after timeout\n"
			        "  sandbox --help                           Show this help\n"
			        "\n"
			        "Options can be combined:\n"
			        "  sandbox --net --fs-ro /usr --timeout 30 make build\n"
			        "\n"
			        "By default, the sandbox creates new mount, PID, UTS, network,\n"
			        "and user namespaces.  Network is blocked unless --net is given.\n"
			        "UID/GID are mapped so the sandboxed process runs as root inside\n"
			        "the namespace but as the current user outside.\n"
			        "\n"
			        "If user namespaces are unavailable, commands run unsandboxed\n"
			        "with a warning.\n");
			*exit_code = 0;
			return TRUE;
		}
	}

	if (argv->len < 2)
	{
		g_printerr("Usage: sandbox [OPTIONS] COMMAND [args...]\n"
		           "Try 'sandbox --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	/* parse options */
	allow_net = FALSE;
	timeout_secs = 0;
	bind_mounts = g_ptr_array_new_with_free_func(
	    (GDestroyNotify)bind_mount_free);
	cmd_start = 0;

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);

		if (strcmp(arg, "--net") == 0)
		{
			allow_net = TRUE;
		}
		else if (strcmp(arg, "--fs-ro") == 0)
		{
			BindMount *bm;

			if (i + 1 >= argv->len)
			{
				g_printerr("sandbox: --fs-ro requires a PATH argument\n");
				g_ptr_array_unref(bind_mounts);
				*exit_code = 1;
				return TRUE;
			}

			i++;
			bm = g_new0(BindMount, 1);
			bm->path = g_strdup(g_ptr_array_index(argv, i));
			bm->read_only = TRUE;
			g_ptr_array_add(bind_mounts, bm);
		}
		else if (strcmp(arg, "--fs-rw") == 0)
		{
			BindMount *bm;

			if (i + 1 >= argv->len)
			{
				g_printerr("sandbox: --fs-rw requires a PATH argument\n");
				g_ptr_array_unref(bind_mounts);
				*exit_code = 1;
				return TRUE;
			}

			i++;
			bm = g_new0(BindMount, 1);
			bm->path = g_strdup(g_ptr_array_index(argv, i));
			bm->read_only = FALSE;
			g_ptr_array_add(bind_mounts, bm);
		}
		else if (strcmp(arg, "--timeout") == 0)
		{
			if (i + 1 >= argv->len)
			{
				g_printerr("sandbox: --timeout requires a SECONDS argument\n");
				g_ptr_array_unref(bind_mounts);
				*exit_code = 1;
				return TRUE;
			}

			i++;
			timeout_secs = atoi(g_ptr_array_index(argv, i));
			if (timeout_secs <= 0)
			{
				g_printerr("sandbox: invalid timeout value '%s'\n",
				           (const gchar *)g_ptr_array_index(argv, i));
				g_ptr_array_unref(bind_mounts);
				*exit_code = 1;
				return TRUE;
			}
		}
		else
		{
			/* first non-option argument — start of command */
			cmd_start = i;
			break;
		}
	}

	if (cmd_start == 0)
	{
		g_printerr("sandbox: no command specified\n"
		           "Usage: sandbox [OPTIONS] COMMAND [args...]\n");
		g_ptr_array_unref(bind_mounts);
		*exit_code = 1;
		return TRUE;
	}

	/* build exec argv from remaining arguments */
	exec_args = g_ptr_array_new();
	for (i = cmd_start; i < argv->len; i++)
		g_ptr_array_add(exec_args, g_ptr_array_index(argv, i));
	g_ptr_array_add(exec_args, NULL);
	exec_argv = (gchar **)exec_args->pdata;

	/* run the command */
	if (self->userns_available)
	{
		*exit_code = run_sandboxed(exec_argv, bind_mounts,
		                           allow_net, timeout_secs);
	}
	else
	{
		g_printerr("sandbox: WARNING — user namespaces unavailable, "
		           "running without sandboxing\n");
		*exit_code = run_unsandboxed(exec_argv, timeout_secs);
	}

	g_ptr_array_free(exec_args, TRUE);
	g_ptr_array_unref(bind_mounts);

	return TRUE;
}

static void
bacon_sandbox_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_sandbox_module_intercept_command;
}

/* ── BaconCompletionProvider ───────────────────────────────────────── */

static GPtrArray *
bacon_sandbox_module_complete(BaconCompletionProvider *provider,
                              const gchar             *line,
                              guint                    cursor_pos)
{
	GPtrArray *results;
	const gchar *trimmed;
	const gchar *after_sandbox;
	const gchar *last_space;
	const gchar *prefix;
	gsize prefix_len;

	static const gchar *options[] = {
		"--net", "--fs-ro", "--fs-rw", "--timeout", "--help", NULL
	};

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* skip leading whitespace */
	trimmed = line;
	while (*trimmed == ' ' || *trimmed == '\t')
		trimmed++;

	if (*trimmed == '\0')
		return NULL;

	/* complete the command name itself */
	if (g_str_has_prefix("sandbox", trimmed) && strchr(trimmed, ' ') == NULL)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("sandbox"));
		return results;
	}

	/* after "sandbox ", complete options if the current token starts with -- */
	if (!g_str_has_prefix(trimmed, "sandbox "))
		return NULL;

	after_sandbox = trimmed + 8;

	/* find the last token being typed */
	last_space = strrchr(after_sandbox, ' ');
	if (last_space != NULL)
		prefix = last_space + 1;
	else
		prefix = after_sandbox;

	/* only complete options (tokens starting with -) */
	if (prefix[0] != '-')
		return NULL;

	prefix_len = strlen(prefix);

	results = g_ptr_array_new_with_free_func(g_free);
	{
		guint i;
		for (i = 0; options[i] != NULL; i++)
		{
			if (prefix_len == 0 || g_str_has_prefix(options[i], prefix))
				g_ptr_array_add(results, g_strdup(options[i]));
		}
	}

	if (results->len == 0)
	{
		g_ptr_array_unref(results);
		return NULL;
	}

	return results;
}

static void
bacon_sandbox_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_sandbox_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_sandbox_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_sandbox_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_sandbox_module_class_init(BaconSandboxModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_sandbox_module_finalize;

	module_class->activate        = bacon_sandbox_module_activate;
	module_class->deactivate      = bacon_sandbox_module_deactivate;
	module_class->get_name        = bacon_sandbox_module_get_name;
	module_class->get_description = bacon_sandbox_module_get_description;
}

static void
bacon_sandbox_module_init(BaconSandboxModule *self)
{
	self->userns_available = FALSE;
	self->checked_userns   = FALSE;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_SANDBOX_MODULE;
}

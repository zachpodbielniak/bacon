/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-child.c - what a forked child does before it is another program */

#define _GNU_SOURCE
#define BACON_COMPILATION
#include "bacon-child-private.h"
#include "bacon-environment.h"
#include "../boxed/bacon-redirection.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

typedef enum {
	STEP_CLOSE,
	STEP_COPY,  /* of a descriptor the child has */
	STEP_OPEN,
	STEP_FAIL   /* what could not be prepared, in its turn */
} StepKind;

typedef struct {
	StepKind     kind;
	int          fd;      /* what is redirected */
	int          source;  /* STEP_COPY */
	const gchar *path;    /* the target, the redirection's own */
	int          flags;   /* STEP_OPEN; the errno of STEP_FAIL */
} Step;

struct _BaconChild
{
	GArray *steps;       /* (element-type Step) */
	GArray *prepared;    /* (element-type int): open until the fork is done */
	int     min_fd;      /* above every descriptor a redirection names */

	gchar  *path;
	gchar **argv;        /* borrowed, or own_argv */
	gchar **own_argv;
	gchar **script_argv; /* container: for a file that is no binary */
	gchar **envp;
	int     state_fd;

	gchar  *message;
	gint    status;
};

/* ---- Before the fork ---- */

/*
 * bacon_child_must_exec:
 *
 * With no other thread there is nobody to hold a lock at the fork, and only
 * this thread could start one.  A system that does not say is taken to have
 * threads, which is slower and never wrong.
 */
gboolean
bacon_child_must_exec(void)
{
	g_autoptr(GDir) tasks = g_dir_open("/proc/self/task", 0, NULL);

	return tasks == NULL || g_dir_read_name(tasks) == NULL ||
	       g_dir_read_name(tasks) != NULL;
}

gboolean
bacon_child_pipe(int fds[2])
{
	guint i;

	if (pipe2(fds, O_CLOEXEC) < 0)
		return FALSE;
	/* A host may have closed 0, 1 or 2, which the child sets up itself. */
	for (i = 0; i < 2; i++) {
		int fd = fds[i];

		if (fd > STDERR_FILENO)
			continue;
		fds[i] = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
		close(fd);
		if (fds[i] < 0) {
			close(fds[1 - i]);
			return FALSE;
		}
	}
	return TRUE;
}

BaconChild *
bacon_child_new(void)
{
	BaconChild *self = g_new0(BaconChild, 1);

	self->steps = g_array_new(FALSE, FALSE, sizeof(Step));
	self->prepared = g_array_new(FALSE, FALSE, sizeof(int));
	self->min_fd = 10;
	self->state_fd = -1;
	return self;
}

void
bacon_child_free(BaconChild *self)
{
	guint i;

	if (self == NULL)
		return;
	for (i = 0; i < self->prepared->len; i++)
		close(g_array_index(self->prepared, int, i));
	g_array_unref(self->prepared);
	g_array_unref(self->steps);
	g_free(self->path);
	g_strfreev(self->own_argv);
	g_free(self->script_argv);
	g_strfreev(self->envp);
	g_free(self->message);
	g_free(self);
}

/* Moves @fd out of the way of the redirections.  Returns: -1 if it cannot. */
static int
keep_prepared(BaconChild *self, int fd)
{
	int kept = fcntl(fd, F_DUPFD_CLOEXEC, self->min_fd);
	int error = errno;

	close(fd);
	errno = error;
	if (kept >= 0)
		g_array_append_val(self->prepared, kept);
	return kept;
}

/*
 * bacon_redirection_open_text:
 *
 * Returns a descriptor the content of a here-string or here-document can
 * be read from, or -1.  Only what a pipe takes at once goes into one:
 * nobody reads it yet, so a longer write would never return.
 */
int
bacon_redirection_open_text(const gchar *text, gboolean newline)
{
	gsize length = strlen(text);
	FILE *file;
	int fd = -1;

	if (length < PIPE_BUF) {
		int fds[2];
		gboolean written;

		if (pipe2(fds, O_CLOEXEC) < 0)
			return -1;
		written = write(fds[1], text, length) == (gssize)length &&
		          (!newline || write(fds[1], "\n", 1) == 1);
		close(fds[1]);
		if (written)
			return fds[0];
		close(fds[0]);
		return -1;
	}

	file = tmpfile();
	if (file == NULL)
		return -1;
	if (fwrite(text, 1, length, file) == length &&
	    (!newline || putc('\n', file) != EOF) && fflush(file) == 0 &&
	    lseek(fileno(file), 0, SEEK_SET) == 0)
		fd = fcntl(fileno(file), F_DUPFD_CLOEXEC, 0);
	fclose(file);
	return fd;
}

static gboolean
is_text(const BaconRedirection *redir)
{
	return redir->mode == BACON_REDIR_HEREDOC ||
	       redir->mode == BACON_REDIR_HERESTRING;
}

void
bacon_child_set_redirections(BaconChild *self, GPtrArray *redirections)
{
	guint i;

	for (i = 0; i < redirections->len; i++) {
		const BaconRedirection *redir = g_ptr_array_index(redirections, i);
		gint64 target = !is_text(redir) && redir->target[0] == '&' ?
		                g_ascii_strtoll(redir->target + 1, NULL, 10) : -1;

		if (redir->source_fd < G_MAXINT && target < G_MAXINT)
			self->min_fd = MAX(self->min_fd, MAX(redir->source_fd, (gint)target) + 1);
	}

	for (i = 0; i < redirections->len; i++) {
		const BaconRedirection *redir = g_ptr_array_index(redirections, i);
		Step step = { STEP_OPEN, -1, -1, NULL, 0 };

		step.fd = redir->source_fd;
		step.path = redir->target;
		if (is_text(redir)) {
			step.kind = STEP_COPY;
			step.source = bacon_redirection_open_text(redir->target,
				redir->mode == BACON_REDIR_HERESTRING);
			if (step.source >= 0)
				step.source = keep_prepared(self, step.source);
			if (step.source < 0) {
				step.kind = STEP_FAIL;
				step.path = "here-document";
				step.flags = errno;
			}
		} else if (g_str_equal(redir->target, "&-")) {
			step.kind = STEP_CLOSE;
		} else if (redir->target[0] == '&' && g_ascii_isdigit(redir->target[1])) {
			gint64 source = g_ascii_strtoll(redir->target + 1, NULL, 10);

			step.kind = source < G_MAXINT ? STEP_COPY : STEP_FAIL;
			step.source = (int)source;
			step.flags = EBADF;
		} else if (redir->mode == BACON_REDIR_INPUT) {
			step.flags = O_RDONLY;
		} else if (redir->mode == BACON_REDIR_APPEND ||
		           redir->mode == BACON_REDIR_ERR_APPEND) {
			step.flags = O_WRONLY | O_CREAT | O_APPEND;
		} else {
			step.flags = O_WRONLY | O_CREAT | (redir->clobber ? O_TRUNC : O_EXCL);
		}
		g_array_append_val(self->steps, step);
	}
}

void
bacon_child_set_failure(BaconChild *self, gchar *message, gint status)
{
	/* The first one is the one that shows. */
	if (self->message != NULL) {
		g_free(message);
		return;
	}
	self->message = message;
	self->status = status;
}

void
bacon_child_set_program(BaconChild *self, BaconShell *shell, const gchar *path,
                        gchar **argv)
{
	guint count = g_strv_length(argv);

	self->argv = argv;
	if (shell != NULL)
		self->envp = bacon_environment_get_environ(bacon_shell_get_environment(shell));
	else
		self->envp = g_get_environ();

	/* The file may have gone since it was looked up. */
	if (path != NULL && strchr(path, '/') != NULL && access(path, X_OK) == 0)
		self->path = g_strdup(path);
	else if (strchr(argv[0], '/') != NULL)
		self->path = g_strdup(argv[0]);
	else if (shell != NULL)
		self->path = bacon_shell_find_in_path(shell, argv[0]);
	else
		self->path = g_find_program_in_path(argv[0]);
	if (self->path == NULL) {
		bacon_child_set_failure(self,
			g_strdup_printf("bacon: %s: command not found\n", argv[0]),
			BACON_EXIT_NOT_FOUND);
		return;
	}

	/* A script without "#!" is one for sh. */
	self->script_argv = g_new0(gchar *, count + 2);
	self->script_argv[0] = (gchar *)"/bin/sh";
	self->script_argv[1] = self->path;
	if (count > 1)
		memcpy(self->script_argv + 2, argv + 1, (count - 1) * sizeof(gchar *));
}

void
bacon_child_set_subshell(BaconChild *self, const gchar *program, int fd)
{
	fd = keep_prepared(self, fd);
	if (fd < 0) {
		bacon_child_set_failure(self,
			g_strdup_printf("bacon: %s\n", g_strerror(errno)), 1);
		return;
	}
	self->state_fd = fd;
	self->path = g_strdup(program);
	self->own_argv = g_new0(gchar *, 4);
	self->own_argv[0] = g_strdup(program);
	self->own_argv[1] = g_strdup("--subshell");
	self->own_argv[2] = g_strdup_printf("%d", fd);
	self->argv = self->own_argv;
	/* What this process has; the shell's own variables are in the state. */
	self->envp = g_get_environ();
}

/* ---- In the child: async-signal-safe calls only ---- */

/* Whether this process is a part of a script's background job. */
static gboolean ignoring_interrupts;

/* What a program expects, whatever this process ignores or handles. */
void
bacon_child_reset_signals(void)
{
	static const int numbers[] = {
		SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD, SIGPIPE
	};
	guint i;

	for (i = 0; i < G_N_ELEMENTS(numbers); i++) {
		if (!ignoring_interrupts || (numbers[i] != SIGINT && numbers[i] != SIGQUIT))
			signal(numbers[i], SIG_DFL);
	}
}

void
bacon_child_ignore_interrupts(void)
{
	ignoring_interrupts = TRUE;
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
}

/*
 * bacon_child_enter_background:
 * @own_group: whether the shell has job control
 *
 * A job of a prompt has a process group, by which it is stopped and resumed.
 * One of a script stays in the group of the script: who ends that, as a time
 * limit does, ends all it has started.  So that a ^C at the terminal still
 * leaves it alone and it does not take what is typed there, it ignores the
 * one and does not read the other.
 */
void
bacon_child_enter_background(gboolean own_group)
{
	int fd;

	if (own_group) {
		setpgid(0, 0);
		return;
	}
	bacon_child_ignore_interrupts();
	if (!isatty(STDIN_FILENO))
		return;
	fd = open("/dev/null", O_RDONLY);
	if (fd > STDIN_FILENO) {
		dup2(fd, STDIN_FILENO);
		close(fd);
	}
}

/* strerror() may allocate, and may take a lock. */
static const char *
error_text(int error)
{
	switch (error) {
	case ENOENT:  return "No such file or directory";
	case EACCES:  return "Permission denied";
	case EISDIR:  return "Is a directory";
	case ENOTDIR: return "Not a directory";
	case EEXIST:  return "cannot overwrite existing file";
	case EBADF:   return "Bad file descriptor";
	case E2BIG:   return "Argument list too long";
	case ENOEXEC: return "Exec format error";
	case ENOMEM:  return "Cannot allocate memory";
	case EMFILE:
	case ENFILE:  return "Too many open files";
	case ETXTBSY: return "Text file busy";
	case ELOOP:   return "Too many levels of symbolic links";
	case ENOSPC:  return "No space left on device";
	case EROFS:   return "Read-only file system";
	case ENXIO:   return "No such device or address";
	case ENAMETOOLONG: return "File name too long";
	default:      return "cannot be used";
	}
}

static void
say(const char *subject, const char *text)
{
	struct iovec parts[5];

	parts[0].iov_base = (void *)"bacon: ";
	parts[1].iov_base = (void *)subject;
	parts[2].iov_base = (void *)": ";
	parts[3].iov_base = (void *)text;
	parts[4].iov_base = (void *)"\n";
	parts[0].iov_len = 7;
	parts[1].iov_len = strlen(subject);
	parts[2].iov_len = 2;
	parts[3].iov_len = strlen(text);
	parts[4].iov_len = 1;
	(void)!writev(STDERR_FILENO, parts, 5);
}

/*
 * bacon_child_redirect:
 *
 * Returns: whether every redirection was made; if not, it has said why
 */
gboolean
bacon_child_redirect(BaconChild *self)
{
	guint i;

	for (i = 0; i < self->steps->len; i++) {
		const Step *step = &g_array_index(self->steps, Step, i);
		int fd;

		switch (step->kind) {
		case STEP_FAIL:
			say(step->path, error_text(step->flags));
			return FALSE;
		case STEP_CLOSE:
			close(step->fd);
			break;
		case STEP_COPY:
			if (dup2(step->source, step->fd) < 0) {
				say(step->path, error_text(errno));
				return FALSE;
			}
			break;
		case STEP_OPEN:
			fd = open(step->path, step->flags, 0644);
			if (fd < 0) {
				say(step->path, error_text(errno));
				return FALSE;
			}
			/* It may be the very one, if that was closed. */
			if (fd != step->fd) {
				if (dup2(fd, step->fd) < 0) {
					say(step->path, error_text(errno));
					return FALSE;
				}
				close(fd);
			}
			break;
		}
	}
	return TRUE;
}

void
bacon_child_exec(BaconChild *self)
{
	if (!bacon_child_redirect(self))
		_exit(1);
	if (self->message != NULL) {
		(void)!write(STDERR_FILENO, self->message, strlen(self->message));
		_exit(self->status);
	}
	if (self->state_fd >= 0)
		fcntl(self->state_fd, F_SETFD, 0);

	execve(self->path, self->argv, self->envp);
	if (errno == ENOEXEC && self->script_argv != NULL)
		execve("/bin/sh", self->script_argv, self->envp);
	if (errno == ENOENT) {
		say(self->argv[0], "command not found");
		_exit(BACON_EXIT_NOT_FOUND);
	}
	say(self->argv[0], error_text(errno));
	_exit(126);
}

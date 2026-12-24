/* SPDX-License-Identifier: AGPL-3.0-or-later */

/*
 * A host with threads that take GLib's locks all the time.  A child forked
 * from it may find a lock taken by a thread it does not have, and waits for
 * ever if it needs that lock.  Each case is a process of its own, which its
 * watchdog ends with all its children, so a hang is a failure.
 */
#define BACON_COMPILATION
#include "core/bacon-builtins.h"
#include "core/bacon-environment.h"
#include "core/bacon-shell.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <unistd.h>

#define RUN_HOST     "--run-host"
#define ROUNDS       (120)
#define PATIENCE     (5)  /* seconds in which one round has to end */
#define EXIT_WRONG   (3)
#define EXIT_NOTHING (4)

typedef struct {
	const gchar *name;
	const gchar *program;  /* "" for a host without the bacon program */
	gboolean     bare;     /* a shell without builtins, as podomation has it */
	const gchar *command;
	const gchar *result;   /* what it leaves in $r */
	GPid         pid;
} HostCase;

static HostCase cases[] = {
	{ "programs", NULL, TRUE, "/bin/true | /bin/cat | /bin/true; r=$?", "0", 0 },
	{ "program-redirected", NULL, TRUE, "/bin/cat <<< a 2>&1 | /bin/grep -c a > /dev/null; r=$?", "0", 0 },
	{ "missing-program", NULL, TRUE, "nosuch 2>/dev/null | /bin/cat; r=${PIPESTATUS[0]}", "127", 0 },
	{ "builtins", NULL, FALSE, "echo a | read y; r=$?", "0", 0 },
	{ "loop", NULL, FALSE, "echo a | while read y; do test $y = a; done; r=$?", "0", 0 },
	{ "group", NULL, FALSE, "{ echo a; echo b; } | /bin/grep -q b; r=$?", "0", 0 },
	{ "function", NULL, FALSE, "f() { read y; return 4; }; echo a | f; r=$?", "4", 0 },
	{ "assignment", NULL, FALSE, "v='x  y'; r=$(echo \"$v\")", "x  y", 0 },
	{ "substitution-pipeline", NULL, FALSE, "r=$(echo a | while read y; do echo $y$y; done)", "aa", 0 },
	{ "subshell", NULL, FALSE, "(exit 5); r=$?", "5", 0 },
	{ "process-substitution", NULL, FALSE, "/bin/grep -q a <(echo a); r=$?", "0", 0 },
	{ "background", NULL, FALSE, "/bin/true & wait $!; { exit 6; } & wait $!; r=$?", "6", 0 },
	{ "command", NULL, FALSE, "command true; command /bin/true; r=$?", "0", 0 },
	/* Without the program: what needs none still works, and what would
	 * have to wait for ever says so. */
	{ "alone/programs", "", TRUE, "/bin/true | /bin/cat; /bin/true & /bin/true; r=$?", "0", 0 },
	{ "alone/builtin", "", FALSE, "echo a | /bin/grep -q a; r=$?", "0", 0 },
	{ "alone/loop", "", FALSE, "/bin/true | while read y; do :; done 2>/dev/null; r=$?", "126", 0 }
};

static volatile gint rounds_done;

static gpointer
take_locks(gpointer data)
{
	for (;;) {
		GObject *object = g_object_new(G_TYPE_OBJECT, NULL);
		gulong handler = g_signal_connect(object, "notify", G_CALLBACK(g_free), NULL);

		g_signal_handler_disconnect(object, handler);
		g_object_set_data(object, "key", object);
		g_intern_string("text");
		g_object_unref(object);
	}
	return data;
}

/* Ends the whole process group: the child that waits is what has to go. */
static gpointer
watch(gpointer data)
{
	gint before = -1;

	for (;;) {
		gint now = g_atomic_int_get(&rounds_done);

		if (now == before)
			kill(0, SIGKILL);
		before = now;
		g_usleep(PATIENCE * G_USEC_PER_SEC);
	}
	return data;
}

static int
run_host(const HostCase *test)
{
	gchar *lines[2] = { NULL, NULL };
	BaconShell *shell;
	guint i;

	setpgid(0, 0);
	for (i = 0; i < 4; i++)
		g_thread_unref(g_thread_new("locks", take_locks, NULL));
	g_thread_unref(g_thread_new("watch", watch, NULL));

	if (test->program != NULL)
		bacon_shell_set_program(test->program);
	shell = bacon_shell_new(BACON_FLAG_NONE);
	if (!test->bare)
		bacon_shell_register_default_builtins(shell);
	for (i = 0; i < ROUNDS; i++) {
		/* It is written to. */
		g_autofree gchar *line = g_strdup(test->command);
		const gchar *result;

		lines[0] = line;
		bacon_environment_unset(bacon_shell_get_environment(shell), "r");
		bacon_shell_execute_lines(shell, lines);
		result = bacon_environment_get(bacon_shell_get_environment(shell), "r");
		if (g_strcmp0(result, test->result) != 0) {
			g_printerr("round %u: r is \"%s\"\n", i, result != NULL ? result : "(unset)");
			_exit(result != NULL ? EXIT_WRONG : EXIT_NOTHING);
		}
		g_atomic_int_inc(&rounds_done);
	}
	/* Not exit(): the threads are in the libraries it would take down. */
	_exit(0);
}

/* A job has a group of its own and outlives a host that was ended: this
 * process adopts it, and leaves nothing behind. */
static void
end_orphans(void)
{
	g_autofree gchar *path = g_strdup_printf("/proc/self/task/%d/children", (int)getpid());

	for (;;) {
		g_autofree gchar *children = NULL;
		g_auto(GStrv) pids = NULL;
		guint i;

		if (!g_file_get_contents(path, &children, NULL, NULL))
			return;
		pids = g_strsplit(g_strstrip(children), " ", -1);
		if (pids[0] == NULL || *pids[0] == '\0')
			return;
		for (i = 0; pids[i] != NULL; i++)
			kill((pid_t)atoi(pids[i]), SIGKILL);
		while (waitpid(-1, NULL, WNOHANG) > 0)
			;
		g_usleep(10000);
	}
}

static void
test_host(gconstpointer data)
{
	const HostCase *test = data;
	int status;

	g_assert_cmpint(test->pid, >, 0);
	g_assert_cmpint(waitpid(test->pid, &status, 0), ==, test->pid);
	if (WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL)
		g_test_message("no round ended in %d seconds: %s", PATIENCE, test->command);
	g_assert_false(WIFSIGNALED(status));
	g_assert_cmpint(WEXITSTATUS(status), ==, 0);
}

int
main(int argc, char **argv)
{
	gint result;
	guint i;

	if (argc == 3 && strcmp(argv[1], RUN_HOST) == 0)
		return run_host(&cases[atoi(argv[2])]);

	g_test_init(&argc, &argv, NULL);
	g_test_set_nonfatal_assertions();
	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *path = g_strconcat("/threaded-host/", cases[i].name, NULL);

		g_test_add_data_func(path, &cases[i], test_host);
	}

#ifdef __linux__
	prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
	/* All at once, or as many hangs would take as many times the patience. */
	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *number = g_strdup_printf("%u", i);
		gchar *host[] = { argv[0], (gchar *)RUN_HOST, number, NULL };
		g_autoptr(GError) error = NULL;

		g_spawn_async(NULL, host, NULL, G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL,
		              &cases[i].pid, &error);
		g_assert_no_error(error);
	}
	result = g_test_run();
	end_orphans();
	return result;
}

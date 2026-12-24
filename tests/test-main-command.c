/* SPDX-License-Identifier: AGPL-3.0-or-later */

/* `bacon -c TEXT` from its command line on, in a character set that has
 * nothing but ASCII and in one that has everything. */
int bacon_test_main(int argc, char **argv);
/* No modules: those installed register types the library here has too. */
#undef BACON_DEV_MODULE_DIR
#undef BACON_MODULEDIR
#define BACON_MODULEDIR "/nonexistent/bacon/modules"
#define main bacon_test_main
#include "../src/main.c"
#include <glib/gstdio.h>
#undef main

typedef struct {
	const gchar *name;
	const gchar *locale;
	const gchar *option;
	const gchar *text;
	const gchar *output;
} CommandCase;

static const CommandCase cases[] = {
	{ "ascii-locale/utf-8", "C", "-c", "printf '%s\\n' \xc3\xa9", "\xc3\xa9\n" },
	{ "utf-8-locale/utf-8", "C.UTF-8", "-c", "printf '%s\\n' \xc3\xa9", "\xc3\xa9\n" },
	/* A file name may be in no character set at all. */
	{ "ascii-locale/bytes", "C", "-c", "x=\xff\xfe; echo $x", "\xff\xfe\n" },
	{ "utf-8-locale/bytes", "C.UTF-8", "-c", "x=\xff\xfe; echo $x", "\xff\xfe\n" },
	/* -i has history, but nobody typed this. */
	{ "exclamation-mark", "C", "-c", "echo one; echo a!b !! '!e' !e", "one\na!b !! !e !e\n" },
	{ "interactive-exclamation-mark", "C", "-ic", "echo one; echo a!b !! !e", "one\na!b !! !e\n" }
};

#define RUN_BACON "--run-bacon"

static const gchar *program;

/* The character set is looked at once in a process, so each case has one. */
static void
test_command(gconstpointer data)
{
	const CommandCase *test = data;
	g_auto(GStrv) environment = g_get_environ();
	g_autoptr(GError) error = NULL;
	g_autofree gchar *output = NULL;
	gchar *argv[] = { (gchar *)program, (gchar *)RUN_BACON, (gchar *)"--norc",
	                  (gchar *)test->option, (gchar *)test->text, NULL };
	gint status;

	environment = g_environ_setenv(environment, "LC_ALL", test->locale, TRUE);
	environment = g_environ_setenv(environment, "HOME", "/nonexistent", TRUE);
	environment = g_environ_setenv(environment, "XDG_CONFIG_HOME", "/nonexistent", TRUE);
	environment = g_environ_unsetenv(environment, "BACON_ARGS");
	g_spawn_sync(NULL, argv, environment, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
	             &output, NULL, &status, &error);
	g_assert_no_error(error);
	g_assert_cmpint(status, ==, 0);
	g_assert_cmpstr(output, ==, test->output);
}

/* Loading a file that is no module is reported, so silence says it was not. */
static void
test_no_modules(void)
{
	g_autofree gchar *directory = g_dir_make_tmp("bacon-modules-XXXXXX", NULL);
	g_autofree gchar *module = g_build_filename(directory, "not-one.so", NULL);
	guint i;

	g_assert_true(g_file_set_contents(module, "x", 1, NULL));
	for (i = 0; i < 2; i++) {
		gchar *argv[] = { (gchar *)program, (gchar *)RUN_BACON, (gchar *)"--norc",
		                  (gchar *)"-M", directory, (gchar *)"-c", (gchar *)"echo ok",
		                  i == 0 ? NULL : (gchar *)"--no-modules", NULL };
		g_auto(GStrv) environment = g_environ_unsetenv(g_get_environ(), "BACON_ARGS");
		g_autofree gchar *output = NULL;
		g_autofree gchar *errors = NULL;
		gint status;

		g_assert_true(g_spawn_sync(NULL, argv, environment, G_SPAWN_DEFAULT, NULL, NULL,
		                           &output, &errors, &status, NULL));
		g_assert_cmpint(status, ==, 0);
		g_assert_cmpstr(output, ==, "ok\n");
		g_assert_true((strstr(errors, "not-one.so") != NULL) == (i == 0));
	}
	g_unlink(module);
	g_rmdir(directory);
}

int
main(int argc, char **argv)
{
	guint i;

	program = argv[0];
	if (argc > 1 && strcmp(argv[1], RUN_BACON) == 0) {
		argv[1] = argv[0];
		return bacon_test_main(argc - 1, argv + 1);
	}
	g_test_init(&argc, &argv, NULL);
	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		g_autofree gchar *path = g_strconcat("/main-command/", cases[i].name, NULL);

		g_test_add_data_func(path, &cases[i], test_command);
	}
	g_test_add_func("/main-command/no-modules", test_no_modules);
	return g_test_run();
}

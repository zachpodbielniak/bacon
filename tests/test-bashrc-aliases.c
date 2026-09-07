/* SPDX-License-Identifier: AGPL-3.0-or-later */

/* Exercise the static importer without running the real startup entry point. */
int bacon_test_main(int argc, char **argv);
#define main bacon_test_main
#include "../src/main.c"
#undef main

#include <glib/gstdio.h>

#define FEDORA_WHICH_WRAPPER "(alias; declare -f) | /usr/bin/which --tty-only --read-alias --read-functions --show-tilde --show-dot"

/* A fake bash emits alias -p records but never evaluates the startup arguments. */
static void
test_import_which(gconstpointer data)
{
	g_autoptr(BaconShell) shell = NULL;
	g_autoptr(GError) error = NULL;
	g_autofree gchar *directory = NULL;
	g_autofree gchar *bash_path = NULL;
	g_autofree gchar *old_path = NULL;
	g_autofree gchar *aliases = NULL;
	g_autofree gchar *quoted_aliases = NULL;
	g_autofree gchar *script = NULL;
	const gchar *which_value;

	which_value = (const gchar *)data;
	shell = bacon_shell_new(BACON_FLAG_NONE);
	bacon_config_set(bacon_shell_get_config(shell), "source_bashrc", "true");
	directory = g_dir_make_tmp("bacon-bashrc-aliases-XXXXXX", &error);
	g_assert_no_error(error);
	g_assert_nonnull(directory);
	bash_path = g_build_filename(directory, "bash", NULL);
	aliases = g_strdup_printf("alias which='%s'\n"
			"alias ll='ls -l'\n"
			"alias other_which='" FEDORA_WHICH_WRAPPER "'\n", which_value);
	quoted_aliases = g_shell_quote(aliases);
	script = g_strdup_printf("#!/bin/sh\n"
			"[ \"$#\" -eq 4 ] && [ \"$1\" = '--login' ] && "
			"[ \"$2\" = '-i' ] && [ \"$3\" = '-c' ] && "
			"[ \"$4\" = 'alias -p' ] || exit 1\n"
			"printf '%%s' %s\n", quoted_aliases);
	g_assert_true(g_file_set_contents(bash_path, script, -1, &error));
	g_assert_no_error(error);
	g_assert_cmpint(g_chmod(bash_path, 0700), ==, 0);

	/* Use only the fixture directory: a missing fake must not find real bash. */
	old_path = g_strdup(g_getenv("PATH"));
	g_assert_true(g_setenv("PATH", directory, TRUE));
	import_bashrc_aliases(shell);
	if (old_path != NULL)
		g_assert_true(g_setenv("PATH", old_path, TRUE));
	else
		g_unsetenv("PATH");
	g_assert_cmpint(g_unlink(bash_path), ==, 0);
	g_assert_cmpint(g_rmdir(directory), ==, 0);

	if (g_str_equal(which_value, FEDORA_WHICH_WRAPPER))
		g_assert_null(bacon_shell_get_alias(shell, "which"));
	else
		g_assert_cmpstr(bacon_shell_get_alias(shell, "which"), ==, which_value);
	g_assert_cmpstr(bacon_shell_get_alias(shell, "ll"), ==, "ls -l");
	g_assert_cmpstr(bacon_shell_get_alias(shell, "other_which"), ==, FEDORA_WHICH_WRAPPER);
}

/* Register exact-match and preservation cases through the same isolated fixture. */
int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add_data_func("/bashrc-aliases/fedora-which-wrapper",
			FEDORA_WHICH_WRAPPER, test_import_which);
	g_test_add_data_func("/bashrc-aliases/custom-which",
			"type -a", test_import_which);
	g_test_add_data_func("/bashrc-aliases/modified-which-wrapper",
			FEDORA_WHICH_WRAPPER " --all", test_import_which);
	return g_test_run();
}

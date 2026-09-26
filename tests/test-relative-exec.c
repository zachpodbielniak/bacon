/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-environment.h"

typedef struct {
    const gchar *name;
    const gchar *command;
    const gchar *output;
    gint status;
} ExecCase;

static const ExecCase cases[] = {
    { "current", "./program 'two words' > out", "./program:two words\n", 23 },
    { "quoted", "'./program' 'two words' > out", "./program:two words\n", 23 },
    { "glob", "./pro* 'two words' > out", "./program:two words\n", 23 },
    { "parent", "cd ..; ./work/program 'two words' > work/out", "./work/program:two words\n", 23 },
    { "chdir", "cd ..; cd work; ./program arg > out", "./program:arg\n", 23 },
    { "pipeline", "./program arg | /bin/cat > out", "./program:arg\n", 0 },
    { "pipefail", "set -o pipefail; ./program arg | /bin/cat > out", "./program:arg\n", 23 },
    { "space", "./space\\ program arg > out", "./space program:arg\n", 23 },
    { "metachar", "./literal\\$\\`\\{\\* arg > out", "./literal$`{*:arg\n", 23 },
    { "symlink", "./link arg > out", "./link:arg\n", 23 },
    { "native-binary", "./native -c 'printf native; exit 19' > out", "native", 19 },
    { "path-unset", "unset PATH; ./program arg > out", "./program:arg\n", 23 },
    { "path-empty", "PATH=; ./program arg > out", "./program:arg\n", 23 },
    { "background", "./program arg > out & wait", "./program:arg\n", 23 }
};

static void
check_exec(gconstpointer data)
{
    const ExecCase *test = data;
    const gchar *names[] = { "program", "space program", "literal$`{*" };
    g_autofree gchar *cwd = g_get_current_dir();
    g_autofree gchar *tmp = g_dir_make_tmp("bacon-relative-XXXXXX", NULL);
    g_autofree gchar *work = g_build_filename(tmp, "work", NULL);
    g_autofree gchar *out = g_build_filename(work, "out", NULL);
    g_autofree gchar *contents = NULL;
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    guint i;

    g_assert_nonnull(tmp);
    g_assert_cmpint(g_mkdir(work, 0700), ==, 0);
    g_assert_cmpint(g_chdir(work), ==, 0);
    for (i = 0; i < G_N_ELEMENTS(names); i++) {
        g_assert_true(g_file_set_contents(names[i],
            "#!/bin/sh\nprintf '%s:%s\\n' \"$0\" \"$1\"\nexit 23\n", -1, NULL));
        g_assert_cmpint(g_chmod(names[i], 0700), ==, 0);
    }
    g_assert_cmpint(symlink("program", "link"), ==, 0);
    g_assert_cmpint(symlink("/bin/sh", "native"), ==, 0);
    bacon_shell_register_default_builtins(shell);
    /* Neither the process PATH nor shell PATH should be needed for ./ paths. */
    bacon_environment_set(bacon_shell_get_environment(shell), "PATH", "/nonexistent");
    bacon_environment_unset(bacon_shell_get_environment(shell), "CDPATH");
    g_assert_cmpint(bacon_shell_execute_line(shell, test->command), ==, test->status);
    g_assert_true(g_file_get_contents(out, &contents, NULL, NULL));
    g_assert_cmpstr(contents, ==, test->output);
    g_assert_cmpuint(bacon_shell_hash_size(shell), ==, 0);
    g_assert_cmpint(g_chdir(work), ==, 0);
    for (i = 0; i < G_N_ELEMENTS(names); i++)
        g_assert_cmpint(g_unlink(names[i]), ==, 0);
    g_assert_cmpint(g_unlink("link"), ==, 0);
    g_assert_cmpint(g_unlink("native"), ==, 0);
    g_assert_cmpint(g_unlink(out), ==, 0);
    g_assert_cmpint(g_chdir(cwd), ==, 0);
    g_assert_cmpint(g_rmdir(work), ==, 0);
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
}

int
main(int argc, char **argv)
{
    guint i;

    g_test_init(&argc, &argv, NULL);
    for (i = 0; i < G_N_ELEMENTS(cases); i++) {
        g_autofree gchar *name = g_strconcat("/relative-exec/", cases[i].name, NULL);

        g_test_add_data_func(name, &cases[i], check_exec);
    }
    return g_test_run();
}

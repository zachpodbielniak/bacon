/*
 * test-tab-complete.c - Comprehensive tests for the tab completion engine
 *
 * Tests the core completion logic (context detection, candidate generation)
 * without requiring an actual readline session.
 */

#define BACON_COMPILATION
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include "src/core/bacon-tab-complete.h"
#include "src/core/bacon-shell.h"
#include "src/core/bacon-environment.h"
#include "src/commands/bacon-command.h"
#include "src/commands/bacon-cd-command.h"
#include "src/commands/bacon-export-command.h"
#include "src/commands/bacon-exit-command.h"
#include "src/bacon-types.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
    BaconShell *shell;
    BaconEnvironment *env;

    shell = bacon_shell_new(0);

    /* Register a few builtins for testing */
    bacon_shell_register_builtin(shell, "cd",
        BACON_COMMAND(g_object_new(BACON_TYPE_CD_COMMAND, NULL)));
    bacon_shell_register_builtin(shell, "export",
        BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));
    bacon_shell_register_builtin(shell, "exit",
        BACON_COMMAND(g_object_new(BACON_TYPE_EXIT_COMMAND, NULL)));

    /* Set up some aliases */
    bacon_shell_set_alias(shell, "ll", "ls -la");
    bacon_shell_set_alias(shell, "la", "ls -a");

    /* Set up some variables */
    env = bacon_shell_get_environment(shell);
    bacon_environment_set(env, "HOME", "/home/test");
    bacon_environment_set(env, "HISTFILE", "/home/test/.bash_history");
    bacon_environment_set(env, "FOO", "bar");
    bacon_environment_set(env, "FOOBAR", "baz");

    return shell;
}

static gboolean
results_contain(GPtrArray   *results,
                const gchar *text)
{
    guint i;

    if (results == NULL)
        return FALSE;

    for (i = 0; i < results->len; i++) {
        if (g_strcmp0(g_ptr_array_index(results, i), text) == 0)
            return TRUE;
    }

    return FALSE;
}

static gboolean
results_sorted(GPtrArray *results)
{
    guint i;

    if (results == NULL || results->len <= 1)
        return TRUE;

    for (i = 1; i < results->len; i++) {
        if (g_strcmp0(g_ptr_array_index(results, i - 1),
                      g_ptr_array_index(results, i)) > 0)
            return FALSE;
    }

    return TRUE;
}

static gboolean
results_no_dups(GPtrArray *results)
{
    guint i;
    guint j;

    if (results == NULL || results->len <= 1)
        return TRUE;

    for (i = 0; i < results->len; i++) {
        for (j = i + 1; j < results->len; j++) {
            if (g_strcmp0(g_ptr_array_index(results, i),
                          g_ptr_array_index(results, j)) == 0)
                return FALSE;
        }
    }

    return TRUE;
}

/* ──────────────────── Context Detection Tests ──────────────────── */

static void
test_context_empty_line(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("", 0, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 0);
}

static void
test_context_command_position(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    /* First word on line */
    ctx = bacon_tab_complete_detect_context("ls", 2, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 0);
}

static void
test_context_partial_command(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("gi", 2, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 0);
}

static void
test_context_after_pipe(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("cat foo | gr", 12, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 10);
}

static void
test_context_after_semicolon(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("cd /tmp; ls", 11, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 9);
}

static void
test_context_after_and(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("true && ec", 10, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    /* "ec" starts at position 8 after "true && " */
    g_assert_cmpuint(word_start, ==, 8);
}

static void
test_context_after_or(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("false || ec", 11, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    /* "ec" starts at position 9 after "false || " */
    g_assert_cmpuint(word_start, ==, 9);
}

static void
test_context_argument(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    /* Second word = argument (file completion) */
    ctx = bacon_tab_complete_detect_context("ls /tm", 6, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_ARGUMENT);
    g_assert_cmpuint(word_start, ==, 3);
}

static void
test_context_argument_space(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    /* After command + space with no partial word yet */
    ctx = bacon_tab_complete_detect_context("ls ", 3, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_ARGUMENT);
    g_assert_cmpuint(word_start, ==, 3);
}

/* Type-like filenames must not change shell argument completion to C. */
static void
test_complete_type_like_arguments(void)
{
	const gchar *lines[] = { "rm GA", "rm int", "cd GA", "cat > GA",
	                        "true | rm GA", "true; rm GA", "ls GA",
	                        "cat GA", "cp GA", "mv GA", "echo GA",
	                        "ll GA", "custom-command GA", "rm -f GA",
	                        "cp integer.txt GA", "true && cat GA",
	                        "false || cat GA" };
	g_autoptr(BaconShell) shell = make_shell();
	g_autofree gchar *old_cwd = g_get_current_dir();
	g_autofree gchar *tmp = g_dir_make_tmp("bacon-completion-XXXXXX", NULL);
	guint i;
	guint word_start;

	g_assert_nonnull(tmp);
	g_assert_cmpint(g_chdir(tmp), ==, 0);
	g_assert_true(g_file_set_contents("GATES.md", "", 0, NULL));
	g_assert_true(g_file_set_contents("integer.txt", "", 0, NULL));
	g_assert_cmpint(g_mkdir("GARDEN", 0700), ==, 0);

	for (i = 0; i < G_N_ELEMENTS(lines); i++) {
		g_autoptr(GPtrArray) results = NULL;

		g_assert_cmpint(bacon_tab_complete_detect_context(lines[i],
		    strlen(lines[i]), &word_start), ==, BACON_COMPLETE_ARGUMENT);
		results = bacon_tab_complete_generate(lines[i], strlen(lines[i]), shell);
		g_assert_nonnull(results);
		g_assert_true(results_contain(results, i == 1 ? "integer.txt" :
		    i == 2 ? "GARDEN/" : "GATES.md"));
		g_assert_false(results_contain(results, "GArray"));
		g_assert_false(results_contain(results, "GAsyncResult"));
	}

	/* Bare type prefixes and actual C expressions retain C completion. */
	g_assert_cmpint(bacon_tab_complete_detect_context("GA", 2,
	    &word_start), ==, BACON_COMPLETE_C_TYPE);
	g_assert_cmpint(bacon_tab_complete_detect_context("int x = GA", 10,
	    &word_start), ==, BACON_COMPLETE_C_FUNC);
	g_assert_cmpint(g_remove("GATES.md"), ==, 0);
	g_assert_cmpint(g_remove("integer.txt"), ==, 0);
	g_assert_cmpint(g_rmdir("GARDEN"), ==, 0);
	g_assert_cmpint(g_chdir(old_cwd), ==, 0);
	g_assert_cmpint(g_rmdir(tmp), ==, 0);
}

static void
test_context_variable(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("echo $HO", 8, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_VARIABLE);
    g_assert_cmpuint(word_start, ==, 5);
}

static void
test_context_variable_bare(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    /* Just $ with no characters after */
    ctx = bacon_tab_complete_detect_context("echo $", 6, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_VARIABLE);
    g_assert_cmpuint(word_start, ==, 5);
}

static void
test_context_c_type(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("int", 3, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_C_TYPE);
}

static void
test_context_c_func(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    /* After C declaration, next word is C function/identifier */
    ctx = bacon_tab_complete_detect_context("int x = g_str", 13, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_C_FUNC);
}

static void
test_context_after_paren(void)
{
    BaconCompleteContext ctx;
    guint word_start;

    ctx = bacon_tab_complete_detect_context("(ec", 3, &word_start);
    g_assert_cmpint(ctx, ==, BACON_COMPLETE_COMMAND);
    g_assert_cmpuint(word_start, ==, 1);
}

/* ──────────────────── Command Completion Tests ──────────────────── */

static void
test_complete_builtins(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("cd", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "cd"));
    g_ptr_array_unref(results);

    results = bacon_tab_complete_generate("ex", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "exit"));
    g_assert_true(results_contain(results, "export"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

/* PATH command completion uses the shell's cached listing. */
static void
test_complete_path_cache(void)
{
    BaconShell *shell;
    BaconEnvironment *env;
    gchar *tmp;
    gchar *probe;
    gchar *old_cwd;
    GPtrArray *results;
    GPtrArray *names;

    tmp = g_dir_make_tmp("bacon-pathcomp-XXXXXX", NULL);
    g_assert_nonnull(tmp);
    old_cwd = g_get_current_dir();
    probe = g_build_filename(tmp, "zzbaconpathprobe", NULL);
    g_assert_true(g_file_set_contents(probe, "#!/bin/sh\nexit 0\n", -1, NULL));
    g_assert_cmpint(g_chmod(probe, 0700), ==, 0);

    shell = make_shell();
    env = bacon_shell_get_environment(shell);
    bacon_environment_set(env, "PATH", tmp);

    names = bacon_shell_list_path_commands(shell);
    g_assert_nonnull(names);
    g_assert_true(results_contain(names, "zzbaconpathprobe"));

    results = bacon_tab_complete_generate("zzbaconpath",
                                          (guint)strlen("zzbaconpath"),
                                          shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "zzbaconpathprobe"));
    g_ptr_array_unref(results);

    /* A second Tab must not need to readdir PATH again, and must
     * still see the same name. */
    results = bacon_tab_complete_generate("zzbaconpath",
                                          (guint)strlen("zzbaconpath"),
                                          shell);
    g_assert_true(results_contain(results, "zzbaconpathprobe"));
    g_ptr_array_unref(results);

    bacon_environment_set(env, "PATH", "/no/such/bacon-path-dir");
    names = bacon_shell_list_path_commands(shell);
    g_assert_false(results_contain(names, "zzbaconpathprobe"));

    g_object_unref(shell);
    g_assert_cmpint(g_unlink(probe), ==, 0);
    g_assert_cmpint(g_chdir(old_cwd), ==, 0);
    g_assert_cmpint(g_rmdir(tmp), ==, 0);
    g_free(probe);
    g_free(tmp);
    g_free(old_cwd);
}

static void
test_complete_aliases(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("ll", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "ll"));
    g_ptr_array_unref(results);

    results = bacon_tab_complete_generate("la", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "la"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_shell_keywords(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("if", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "if"));
    g_ptr_array_unref(results);

    results = bacon_tab_complete_generate("wh", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "while"));
    g_ptr_array_unref(results);

    results = bacon_tab_complete_generate("fo", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "for"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_command_after_pipe(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* After pipe, should be in command position */
    results = bacon_tab_complete_generate("cat foo | ex", 12, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "exit"));
    g_assert_true(results_contain(results, "export"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

/* ──────────────────── Variable Completion Tests ──────────────────── */

static void
test_complete_variable_prefix(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("echo $HO", 8, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "$HOME"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_variable_foo(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("echo $FOO", 9, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "$FOO"));
    g_assert_true(results_contain(results, "$FOOBAR"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_variable_bare_dollar(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Bare $ should show all variables + specials */
    results = bacon_tab_complete_generate("echo $", 6, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "$HOME"));
    g_assert_true(results_contain(results, "$FOO"));
    g_assert_true(results_contain(results, "$?"));
    g_assert_true(results_contain(results, "$$"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_variable_no_match(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("echo $ZZZZZZZ", 14, shell);
    g_assert_null(results);

    g_object_unref(shell);
}

/* ──────────────────── File Completion Tests ──────────────────── */

static void
test_complete_file_slash_tmp(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* /tmp should exist and have contents */
    results = bacon_tab_complete_generate("ls /tmp/", 8, shell);
    /* Can't assert specific files, but it should return something
     * (or NULL if /tmp is empty, which is unlikely) */
    if (results != NULL) {
        g_assert_cmpuint(results->len, >, 0);
        g_ptr_array_unref(results);
    }

    g_object_unref(shell);
}

static void
test_complete_file_tilde(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* ~ should expand and list home directory contents */
    results = bacon_tab_complete_generate("ls ~/", 5, shell);
    if (results != NULL) {
        g_assert_cmpuint(results->len, >, 0);
        g_ptr_array_unref(results);
    }

    g_object_unref(shell);
}

static void
test_complete_file_relative(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* . should complete to local directory entries */
    results = bacon_tab_complete_generate("ls ./", 5, shell);
    if (results != NULL) {
        g_assert_cmpuint(results->len, >, 0);
        g_ptr_array_unref(results);
    }

    g_object_unref(shell);
}

/* ──────────────────── C Completion Tests ──────────────────── */

static void
test_complete_c_type_keyword(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("in", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "int"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_c_glib_type(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("gch", 3, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "gchar"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_c_func_glib(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* After a C declaration, complete g_ functions */
    results = bacon_tab_complete_generate("int x = g_str", 13, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "g_strdup"));
    g_assert_true(results_contain(results, "g_strdup_printf"));
    g_assert_true(results_contain(results, "g_strconcat"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_c_func_printf(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("int x = print", 13, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "printf"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_c_keyword(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* C keywords in C context */
    results = bacon_tab_complete_generate("int x = 0; ret", 15, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "return"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_complete_c_gobject_type(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("GL", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "GList"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

/* ──────────────────── Sorting and Deduplication Tests ──────────────────── */

static void
test_results_sorted(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    results = bacon_tab_complete_generate("ex", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_sorted(results));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_results_no_duplicates(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* "cd" exists as both a builtin and possibly in PATH — no dups */
    results = bacon_tab_complete_generate("cd", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_no_dups(results));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

/* ──────────────────── Edge Cases ──────────────────── */

static void
test_edge_empty_input(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Empty line — should return lots of commands */
    results = bacon_tab_complete_generate("", 0, shell);
    g_assert_nonnull(results);
    g_assert_cmpuint(results->len, >, 0);
    /* Should include builtins */
    g_assert_true(results_contain(results, "cd"));
    g_assert_true(results_contain(results, "exit"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_only_spaces(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Just spaces — still command position */
    results = bacon_tab_complete_generate("   ", 3, shell);
    g_assert_nonnull(results);
    g_assert_cmpuint(results->len, >, 0);
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_cursor_at_zero(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Cursor at position 0 even with content */
    results = bacon_tab_complete_generate("ls foo", 0, shell);
    g_assert_nonnull(results);
    g_assert_cmpuint(results->len, >, 0);
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_multiple_pipes(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* After multiple pipes */
    results = bacon_tab_complete_generate("cat f | grep x | so", 19, shell);
    g_assert_nonnull(results);
    /* "so" should match sort or source in command position */
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_redirect(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* After > redirect — should be argument/file context */
    results = bacon_tab_complete_generate("echo hi > /tm", 13, shell);
    g_assert_nonnull(results);
    /* Should complete /tmp */
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_c_type_with_spaces(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* C type after leading spaces */
    results = bacon_tab_complete_generate("  in", 4, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "int"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_hidden_files(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Typing a dot should show hidden files */
    results = bacon_tab_complete_generate("ls ./.", 5, shell);
    /* Might be NULL if no dot files, but shouldn't crash */
    if (results != NULL)
        g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_no_path_env(void)
{
    BaconShell *shell;
    BaconEnvironment *env;
    GPtrArray *results;

    shell = make_shell();
    env = bacon_shell_get_environment(shell);

    /* Unset PATH — should still return builtins/aliases/keywords */
    bacon_environment_unset(env, "PATH");

    results = bacon_tab_complete_generate("cd", 2, shell);
    g_assert_nonnull(results);
    g_assert_true(results_contain(results, "cd"));
    g_ptr_array_unref(results);

    g_object_unref(shell);
}

static void
test_edge_long_prefix_no_match(void)
{
    BaconShell *shell;
    GPtrArray *results;

    shell = make_shell();

    /* Very long prefix that matches nothing */
    results = bacon_tab_complete_generate(
        "zzzzzzzzzzzzzzzzzzzzzzzzzz", 26, shell);
    g_assert_null(results);

    g_object_unref(shell);
}

/* ──────────────────── Main ──────────────────── */

int
main(int   argc,
     char *argv[])
{
    g_test_init(&argc, &argv, NULL);

    /* Context detection */
    g_test_add_func("/tab-complete/context/empty-line",
                    test_context_empty_line);
    g_test_add_func("/tab-complete/context/command-position",
                    test_context_command_position);
    g_test_add_func("/tab-complete/context/partial-command",
                    test_context_partial_command);
    g_test_add_func("/tab-complete/context/after-pipe",
                    test_context_after_pipe);
    g_test_add_func("/tab-complete/context/after-semicolon",
                    test_context_after_semicolon);
    g_test_add_func("/tab-complete/context/after-and",
                    test_context_after_and);
    g_test_add_func("/tab-complete/context/after-or",
                    test_context_after_or);
    g_test_add_func("/tab-complete/context/argument",
                    test_context_argument);
    g_test_add_func("/tab-complete/context/argument-space",
                    test_context_argument_space);
    g_test_add_func("/tab-complete/context/variable",
                    test_context_variable);
    g_test_add_func("/tab-complete/context/variable-bare",
                    test_context_variable_bare);
    g_test_add_func("/tab-complete/context/c-type",
                    test_context_c_type);
    g_test_add_func("/tab-complete/context/c-func",
                    test_context_c_func);
    g_test_add_func("/tab-complete/context/after-paren",
                    test_context_after_paren);

    /* Command completion */
    g_test_add_func("/tab-complete/command/builtins",
                    test_complete_builtins);
    g_test_add_func("/tab-complete/command/path-cache",
                    test_complete_path_cache);
    g_test_add_func("/tab-complete/command/aliases",
                    test_complete_aliases);
    g_test_add_func("/tab-complete/command/shell-keywords",
                    test_complete_shell_keywords);
    g_test_add_func("/tab-complete/command/after-pipe",
                    test_complete_command_after_pipe);

    /* Variable completion */
    g_test_add_func("/tab-complete/variable/prefix",
                    test_complete_variable_prefix);
    g_test_add_func("/tab-complete/variable/foo",
                    test_complete_variable_foo);
    g_test_add_func("/tab-complete/variable/bare-dollar",
                    test_complete_variable_bare_dollar);
    g_test_add_func("/tab-complete/variable/no-match",
                    test_complete_variable_no_match);

    /* File completion */
    g_test_add_func("/tab-complete/file/type-like-arguments",
                    test_complete_type_like_arguments);
    g_test_add_func("/tab-complete/file/slash-tmp",
                    test_complete_file_slash_tmp);
    g_test_add_func("/tab-complete/file/tilde",
                    test_complete_file_tilde);
    g_test_add_func("/tab-complete/file/relative",
                    test_complete_file_relative);

    /* C completion */
    g_test_add_func("/tab-complete/c/type-keyword",
                    test_complete_c_type_keyword);
    g_test_add_func("/tab-complete/c/glib-type",
                    test_complete_c_glib_type);
    g_test_add_func("/tab-complete/c/func-glib",
                    test_complete_c_func_glib);
    g_test_add_func("/tab-complete/c/func-printf",
                    test_complete_c_func_printf);
    g_test_add_func("/tab-complete/c/keyword",
                    test_complete_c_keyword);
    g_test_add_func("/tab-complete/c/gobject-type",
                    test_complete_c_gobject_type);

    /* Sorting and deduplication */
    g_test_add_func("/tab-complete/quality/sorted",
                    test_results_sorted);
    g_test_add_func("/tab-complete/quality/no-duplicates",
                    test_results_no_duplicates);

    /* Edge cases */
    g_test_add_func("/tab-complete/edge/empty-input",
                    test_edge_empty_input);
    g_test_add_func("/tab-complete/edge/only-spaces",
                    test_edge_only_spaces);
    g_test_add_func("/tab-complete/edge/cursor-at-zero",
                    test_edge_cursor_at_zero);
    g_test_add_func("/tab-complete/edge/multiple-pipes",
                    test_edge_multiple_pipes);
    g_test_add_func("/tab-complete/edge/redirect",
                    test_edge_redirect);
    g_test_add_func("/tab-complete/edge/c-type-with-spaces",
                    test_edge_c_type_with_spaces);
    g_test_add_func("/tab-complete/edge/hidden-files",
                    test_edge_hidden_files);
    g_test_add_func("/tab-complete/edge/no-path-env",
                    test_edge_no_path_env);
    g_test_add_func("/tab-complete/edge/long-prefix-no-match",
                    test_edge_long_prefix_no_match);

    return g_test_run();
}

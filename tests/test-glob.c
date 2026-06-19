/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-glob.c - Tests for filename expansion (globbing).
 *
 * Covers the cases that distinguish correct glob behavior from naive
 * substring matching:
 *   - bare patterns expand, quoted patterns do NOT
 *   - escaped metacharacters are literal
 *   - no-match keeps the literal pattern (bash default / non-nullglob)
 *   - hidden-file dot rule
 *   - bracket classes, question mark, nested dirs, absolute paths
 *   - multiple patterns, glob inside a pipeline, glob as the command word
 *
 * Each test runs in its own temp directory (chdir'd into) so relative
 * globs resolve against a known fixture, then restores cwd and removes
 * the tree.  stdout is captured via the shell `> tmpfile` redirect,
 * matching the convention in test-redirections.c.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-environment.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/boxed/bacon-token.h"

/* ---- Shell fixture ---- */

static BaconShell *
make_shell(void)
{
    BaconShell *shell;

    shell = bacon_shell_new(0);
    bacon_shell_register_builtin(shell, "echo",
        BACON_COMMAND(bacon_echo_command_new()));
    bacon_shell_register_builtin(shell, "export",
        BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));

    return shell;
}

/* ---- File helpers ---- */

static gchar *
make_tmpfile(void)
{
    gchar *path = NULL;
    gint fd;

    fd = g_file_open_tmp("bacon-glob-out-XXXXXX", &path, NULL);
    g_assert_cmpint(fd, >=, 0);
    close(fd);

    return path;
}

static gchar *
read_file(const gchar *path)
{
    gchar *contents = NULL;
    gsize len;

    g_file_get_contents(path, &contents, &len, NULL);

    return contents;
}

static gchar *
make_glob_dir(void)
{
    gchar *dir;

    dir = g_dir_make_tmp("bacon-glob-XXXXXX", NULL);
    g_assert_nonnull(dir);

    return dir;
}

static void
touch(const gchar *dir, const gchar *name)
{
    gchar *path;
    FILE *f;

    path = g_build_filename(dir, name, NULL);
    f = fopen(path, "w");
    g_assert_nonnull(f);
    fclose(f);
    g_free(path);
}

static void
write_file(const gchar *dir, const gchar *name, const gchar *contents)
{
    gchar *path;
    FILE *f;

    path = g_build_filename(dir, name, NULL);
    f = fopen(path, "w");
    g_assert_nonnull(f);
    fputs(contents, f);
    fclose(f);
    g_free(path);
}

static void
rm_rf(const gchar *dir)
{
    gchar *cmd;

    cmd = g_strdup_printf("rm -rf '%s'", dir);
    system(cmd);
    g_free(cmd);
}

/*
 * run_capture:
 * @shell: a BaconShell
 * @line: a shell command line (MUST NOT already contain a stdout redirect)
 *
 * Runs @line with stdout redirected to a temp file and returns the
 * captured output with trailing newlines stripped. Free with g_free().
 */
static gchar *
run_capture(BaconShell *shell, const gchar *line)
{
    gchar *tmp;
    gchar *cmd;
    gchar *contents;

    tmp = make_tmpfile();
    cmd = g_strdup_printf("%s > %s", line, tmp);
    bacon_shell_execute_line(shell, cmd);
    g_free(cmd);

    fflush(stdout);
    contents = read_file(tmp);
    unlink(tmp);
    g_free(tmp);

    if (contents != NULL) {
        gsize len;

        len = strlen(contents);
        while (len > 0 && contents[len - 1] == '\n') {
            contents[len - 1] = '\0';
            len--;
        }
    }

    return contents;
}

/*
 * Fixture wrapper: create a fresh temp dir, chdir into it, run the test
 * body (which receives the dir path), then restore cwd and clean up.
 */
static void
with_glob_dir(void (*body)(BaconShell *shell, const gchar *dir))
{
    BaconShell *shell;
    gchar *dir;
    gchar *cwd;

    shell = make_shell();
    dir = make_glob_dir();
    cwd = g_get_current_dir();
    g_assert_cmpint(chdir(dir), ==, 0);

    body(shell, dir);

    g_assert_cmpint(chdir(cwd), ==, 0);
    rm_rf(dir);
    g_free(cwd);
    g_free(dir);
    g_object_unref(shell);
}

/* ================================================================
 *                    BASIC EXPANSION
 * ================================================================ */

static void
glob_basic(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");
    touch(dir, "c.h");

    out = run_capture(shell, "echo *.c");
    g_assert_cmpstr(out, ==, "a.c b.c");
    g_free(out);
}

static void
test_glob_basic(void)
{
    with_glob_dir(glob_basic);
}

static void
glob_no_match_keeps_literal(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");

    out = run_capture(shell, "echo *.nosuch");
    g_assert_cmpstr(out, ==, "*.nosuch");
    g_free(out);
}

static void
test_glob_no_match(void)
{
    with_glob_dir(glob_no_match_keeps_literal);
}

static void
glob_empty_dir_star(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    (void)dir;

    out = run_capture(shell, "echo *");
    g_assert_cmpstr(out, ==, "*");
    g_free(out);
}

static void
test_glob_empty_dir_star(void)
{
    with_glob_dir(glob_empty_dir_star);
}

/* ================================================================
 *                    QUOTING / ESCAPING (the critical guards)
 * ================================================================ */

static void
glob_quoted_no_expand(BaconShell *shell, const gchar *dir)
{
    BaconEnvironment *env;
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");

    /* Seed x='*.c' via the environment API (the assignment parser's
     * handling of ';' on the same line is a separate, pre-existing
     * issue; here we isolate the glob behavior). */
    env = bacon_shell_get_environment(shell);
    bacon_environment_set(env, "x", "*.c");

    /* "$x" — the expanded *.c is inside double quotes, so it must NOT
     * be globbed; the literal pattern is echoed. */
    out = run_capture(shell, "echo \"$x\"");
    g_assert_cmpstr(out, ==, "*.c");
    g_free(out);

    /* $x (unquoted) — the expanded *.c is bare, so it MUST glob. */
    out = run_capture(shell, "echo $x");
    g_assert_cmpstr(out, ==, "a.c b.c");
    g_free(out);
}

static void
test_glob_quoted_no_expand(void)
{
    with_glob_dir(glob_quoted_no_expand);
}

static void
glob_single_quoted_pattern(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");

    out = run_capture(shell, "echo '*.c'");
    g_assert_cmpstr(out, ==, "*.c");
    g_free(out);
}

static void
test_glob_single_quoted(void)
{
    with_glob_dir(glob_single_quoted_pattern);
}

static void
glob_mixed_quoted_unquoted(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "fooa.c");
    touch(dir, "foob.c");

    /* The glob char is inside double quotes -> literal, no expansion. */
    out = run_capture(shell, "echo foo\"*.c\"");
    g_assert_cmpstr(out, ==, "foo*.c");
    g_free(out);

    /* The glob char is bare -> expanded, with the foo prefix. */
    out = run_capture(shell, "echo foo*.c");
    g_assert_cmpstr(out, ==, "fooa.c foob.c");
    g_free(out);
}

static void
test_glob_mixed(void)
{
    with_glob_dir(glob_mixed_quoted_unquoted);
}

static void
glob_escaped_metachar(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");

    out = run_capture(shell, "echo \\*.c");
    g_assert_cmpstr(out, ==, "*.c");
    g_free(out);
}

static void
test_glob_escaped(void)
{
    with_glob_dir(glob_escaped_metachar);
}

/* A quoted prefix followed by a bare glob char must still expand. */
static void
glob_quoted_prefix_bare_glob(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "fooa.c");
    touch(dir, "foob.c");

    out = run_capture(shell, "echo \"foo\"*.c");
    g_assert_cmpstr(out, ==, "fooa.c foob.c");
    g_free(out);
}

static void
test_glob_quoted_prefix_bare_glob(void)
{
    with_glob_dir(glob_quoted_prefix_bare_glob);
}

/* ================================================================
 *                    PATTERN FORMS
 * ================================================================ */

static void
glob_bracket_class(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");
    touch(dir, "c.c");

    out = run_capture(shell, "echo [ab].c");
    g_assert_cmpstr(out, ==, "a.c b.c");
    g_free(out);

    /* Negation via the caret form [^a].  The [!a] form is also valid
     * glob syntax, but bacon's history expansion is always enabled and
     * would treat the bare ! as a history reference; that interaction is
     * outside the scope of the glob pass, so we exercise negation with
     * the caret form here. */
    out = run_capture(shell, "echo [^a].c");
    g_assert_cmpstr(out, ==, "b.c c.c");
    g_free(out);
}

static void
test_glob_bracket(void)
{
    with_glob_dir(glob_bracket_class);
}

static void
glob_question_mark(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "bb.c");

    out = run_capture(shell, "echo ?.c");
    g_assert_cmpstr(out, ==, "a.c");
    g_free(out);
}

static void
test_glob_question(void)
{
    with_glob_dir(glob_question_mark);
}

static void
glob_star_only(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");
    touch(dir, ".hidden");

    /* * does not match hidden files. */
    out = run_capture(shell, "echo *");
    g_assert_cmpstr(out, ==, "a.c b.c");
    g_free(out);
}

static void
test_glob_star_only(void)
{
    with_glob_dir(glob_star_only);
}

static void
glob_hidden_files(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, ".foo");
    touch(dir, "visible");

    /* * does not match dotfiles. */
    out = run_capture(shell, "echo *");
    g_assert_cmpstr(out, ==, "visible");
    g_free(out);

    /* .* matches dotfiles.  NOTE: unlike bash, bacon's glob engine does
     * not synthesize the "." and ".." entries (g_file_enumerate_children
     * does not yield them), so they are absent from the result.  This is
     * an intentional, documented divergence from bash. */
    out = run_capture(shell, "echo .*");
    g_assert_cmpstr(out, ==, ".foo");
    g_free(out);
}

static void
test_glob_hidden(void)
{
    with_glob_dir(glob_hidden_files);
}

/* ================================================================
 *                    PATH FORMS
 * ================================================================ */

static void
glob_nested_dir(BaconShell *shell, const gchar *dir)
{
    gchar *subdir;
    gchar *out;

    subdir = g_build_filename(dir, "sub", NULL);
    g_assert_cmpint(g_mkdir_with_parents(subdir, 0755), ==, 0);
    touch(subdir, "a.c");
    touch(subdir, "b.c");

    out = run_capture(shell, "echo sub/*.c");
    g_assert_cmpstr(out, ==, "sub/a.c sub/b.c");
    g_free(out);

    g_free(subdir);
}

static void
test_glob_nested_dir(void)
{
    with_glob_dir(glob_nested_dir);
}

static void
glob_absolute_path(BaconShell *shell, const gchar *dir)
{
    gchar *pattern;
    gchar *expected;
    gchar *out;

    (void)shell;

    touch(dir, "a.c");
    touch(dir, "b.c");

    pattern = g_strdup_printf("echo %s/*.c", dir);
    expected = g_strdup_printf("%s/a.c %s/b.c", dir, dir);

    out = run_capture(shell, pattern);
    g_assert_cmpstr(out, ==, expected);
    g_free(out);
    g_free(pattern);
    g_free(expected);
}

static void
test_glob_absolute(void)
{
    with_glob_dir(glob_absolute_path);
}

static void
glob_multiple_patterns(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");
    touch(dir, "c.h");
    touch(dir, "d.h");

    out = run_capture(shell, "echo *.c *.h");
    g_assert_cmpstr(out, ==, "a.c b.c c.h d.h");
    g_free(out);
}

static void
test_glob_multiple_patterns(void)
{
    with_glob_dir(glob_multiple_patterns);
}

/* ================================================================
 *                    INTERACTION WITH OTHER FEATURES
 * ================================================================ */

static void
glob_in_pipeline(BaconShell *shell, const gchar *dir)
{
    gchar *out;

    touch(dir, "a.c");
    touch(dir, "b.c");
    touch(dir, "c.h");

    /* Glob expands before the pipe; wc -w counts the resulting words.
     * (wc -l would be 1 either way since echo writes one line.) */
    out = run_capture(shell, "echo *.c | wc -w");
    g_assert_cmpstr(out, ==, "2");
    g_free(out);
}

static void
test_glob_in_pipeline(void)
{
    with_glob_dir(glob_in_pipeline);
}

static void
glob_as_command_word(BaconShell *shell, const gchar *dir)
{
    gchar *script;
    gchar *out;

    write_file(dir, "script.sh", "#!/bin/sh\necho hello-from-script\n");
    script = g_build_filename(dir, "script.sh", NULL);
    g_assert_cmpint(chmod(script, 0755), ==, 0);
    g_free(script);

    out = run_capture(shell, "./scr*.sh");
    g_assert_cmpstr(out, ==, "hello-from-script");
    g_free(out);
}

static void
test_glob_command_word(void)
{
    with_glob_dir(glob_as_command_word);
}

/* ================================================================
 *                    TOKEN-LEVEL FLAG (direct API)
 * ================================================================ */

/* Verify the tokenizer sets the globbable flag exactly for words whose
 * glob metacharacters are unquoted.  This is the invariant the exec-time
 * glob pass relies on, so we pin it down at the token layer too. */

static void
test_glob_token_flag(void)
{
    BaconShell *shell;
    BaconParser *parser;
    GPtrArray *tokens;
    BaconToken *word;
    guint i;

    shell = make_shell();
    parser = bacon_parser_new(shell);

    /* echo a*.c "b*.c" 'c*.c' d\*.c e.c */
    tokens = bacon_parser_tokenize(parser,
                                   "echo a*.c \"b*.c\" 'c*.c' d\\*.c e.c");
    g_assert_nonnull(tokens);

    /* Collect just the WORD tokens after "echo". */
    word = NULL;
    i = 0;
    while (i < tokens->len) {
        BaconToken *t;

        t = g_ptr_array_index(tokens, i);
        if (t->type == BACON_TOKEN_WORD &&
            g_strcmp0(bacon_token_get_text(t), "echo") == 0) {
            break;
        }
        i++;
    }
    i++;  /* skip echo */

    /* a*.c  -> globbable TRUE */
    g_assert_cmpint(i, <, (gint)tokens->len);
    word = g_ptr_array_index(tokens, i);
    g_assert_cmpstr(bacon_token_get_text(word), ==, "a*.c");
    g_assert_true(bacon_token_get_globbable(word));
    i++;

    /* "b*.c" -> globbable FALSE (double quoted) */
    g_assert_cmpint(i, <, (gint)tokens->len);
    word = g_ptr_array_index(tokens, i);
    g_assert_cmpstr(bacon_token_get_text(word), ==, "b*.c");
    g_assert_false(bacon_token_get_globbable(word));
    i++;

    /* 'c*.c' -> globbable FALSE (single quoted) */
    g_assert_cmpint(i, <, (gint)tokens->len);
    word = g_ptr_array_index(tokens, i);
    g_assert_cmpstr(bacon_token_get_text(word), ==, "c*.c");
    g_assert_false(bacon_token_get_globbable(word));
    i++;

    /* d\*.c -> globbable FALSE (escaped) */
    g_assert_cmpint(i, <, (gint)tokens->len);
    word = g_ptr_array_index(tokens, i);
    g_assert_cmpstr(bacon_token_get_text(word), ==, "d*.c");
    g_assert_false(bacon_token_get_globbable(word));
    i++;

    /* e.c -> globbable FALSE (no metachars) */
    g_assert_cmpint(i, <, (gint)tokens->len);
    word = g_ptr_array_index(tokens, i);
    g_assert_cmpstr(bacon_token_get_text(word), ==, "e.c");
    g_assert_false(bacon_token_get_globbable(word));

    g_ptr_array_unref(tokens);
    g_object_unref(parser);
    g_object_unref(shell);
}

/* ---- main ---- */

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/glob/basic", test_glob_basic);
    g_test_add_func("/glob/no-match-keeps-literal", test_glob_no_match);
    g_test_add_func("/glob/empty-dir-star", test_glob_empty_dir_star);

    g_test_add_func("/glob/quoted-no-expand", test_glob_quoted_no_expand);
    g_test_add_func("/glob/single-quoted-pattern", test_glob_single_quoted);
    g_test_add_func("/glob/mixed-quoted-unquoted", test_glob_mixed);
    g_test_add_func("/glob/escaped-metachar", test_glob_escaped);
    g_test_add_func("/glob/quoted-prefix-bare-glob",
                    test_glob_quoted_prefix_bare_glob);

    g_test_add_func("/glob/bracket-class", test_glob_bracket);
    g_test_add_func("/glob/question-mark", test_glob_question);
    g_test_add_func("/glob/star-only", test_glob_star_only);
    g_test_add_func("/glob/hidden-files", test_glob_hidden);

    g_test_add_func("/glob/nested-dir", test_glob_nested_dir);
    g_test_add_func("/glob/absolute-path", test_glob_absolute);
    g_test_add_func("/glob/multiple-patterns", test_glob_multiple_patterns);

    g_test_add_func("/glob/in-pipeline", test_glob_in_pipeline);
    g_test_add_func("/glob/as-command-word", test_glob_command_word);

    g_test_add_func("/glob/token-flag", test_glob_token_flag);

    return g_test_run();
}
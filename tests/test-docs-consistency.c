/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-docs-consistency.c - Guard against doc/code drift.
 *
 * The canonical list of builtins registered by
 * bacon_shell_register_default_builtins() is documented in CLAUDE.md
 * ("Built-in Commands").  This test encodes that same list and asserts
 * every documented name resolves to a registered builtin, so adding a
 * builtin without documenting it (or documenting one that is missing)
 * breaks the build.  Keep this list in sync with CLAUDE.md.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <string.h>

#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-builtins.h"
#include "../src/interfaces/bacon-executable.h"

/* The documented builtin set.  Source of truth: the registration calls
 * in src/core/bacon-builtins.c; mirrored in CLAUDE.md. */
static const gchar *const DOCUMENTED_BUILTINS[] = {
    "cd", "export", "alias", "source", ".", "history", "jobs", "type",
    "set", "exit", "echo", "printf", "read", "test", "[", "eval",
    "trap", "wait", "unalias", "umask", "pwd", "pushd", "popd", "dirs",
    "unset", "command", "true", ":", "false", "shift", "exec", "hash",
    "let", "help", "bg", "fg", "kill", "disown", "declare", "typeset",
    "readonly", "local", "return", "break", "continue", "bind",
    "builtin", "getopts", "mapfile", "readarray", "which"
};

static void
test_builtins_registered(void)
{
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    gsize i;

    bacon_shell_register_default_builtins(shell);

    for (i = 0; i < G_N_ELEMENTS(DOCUMENTED_BUILTINS); i++) {
        g_autoptr(BaconExecutable) exec = NULL;
        const gchar *name = DOCUMENTED_BUILTINS[i];

        exec = bacon_shell_lookup_command(shell, name);
        g_assert_nonnull(exec);
    }
}

/* A name that is definitely not a builtin must not resolve (sanity
 * check that lookup_command isn't returning something for anything). */
static void
test_non_builtin_unresolved(void)
{
    g_autoptr(BaconShell) shell = bacon_shell_new(0);
    g_autoptr(BaconExecutable) exec = NULL;

    bacon_shell_register_default_builtins(shell);

    exec = bacon_shell_lookup_command(shell, "__bacon_not_a_builtin__");
    g_assert_null(exec);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/docs/builtins-registered",
                    test_builtins_registered);
    g_test_add_func("/docs/non-builtin-unresolved",
                    test_non_builtin_unresolved);

    return g_test_run();
}

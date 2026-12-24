/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-builtins.c - Register all default shell builtins */

#define BACON_COMPILATION

#include "bacon-builtins.h"
#include "bacon-shell-private.h"
#include "bacon-shell.h"
#include "../commands/bacon-cd-command.h"
#include "../commands/bacon-export-command.h"
#include "../commands/bacon-alias-command.h"
#include "../commands/bacon-source-command.h"
#include "../commands/bacon-history-command.h"
#include "../commands/bacon-jobs-command.h"
#include "../commands/bacon-type-command.h"
#include "../commands/bacon-which-command.h"
#include "../commands/bacon-set-command.h"
#include "../commands/bacon-exit-command.h"
#include "../commands/bacon-echo-command.h"
#include "../commands/bacon-printf-command.h"
#include "../commands/bacon-read-command.h"
#include "../commands/bacon-test-command.h"
#include "../commands/bacon-eval-command.h"
#include "../commands/bacon-trap-command.h"
#include "../commands/bacon-wait-command.h"
#include "../commands/bacon-unalias-command.h"
#include "../commands/bacon-umask-command.h"
#include "../commands/bacon-pwd-command.h"
#include "../commands/bacon-pushd-command.h"
#include "../commands/bacon-unset-command.h"
#include "../commands/bacon-command-command.h"
#include "../commands/bacon-true-command.h"
#include "../commands/bacon-false-command.h"
#include "../commands/bacon-shift-command.h"
#include "../commands/bacon-exec-command.h"
#include "../commands/bacon-hash-command.h"
#include "../commands/bacon-let-command.h"
#include "../commands/bacon-help-command.h"
#include "../commands/bacon-bg-command.h"
#include "../commands/bacon-fg-command.h"
#include "../commands/bacon-kill-command.h"
#include "../commands/bacon-disown-command.h"
#include "../commands/bacon-builtin-command.h"
#include "../commands/bacon-getopts-command.h"
#include "../commands/bacon-declare-command.h"
#include "../commands/bacon-readonly-command.h"
#include "../commands/bacon-local-command.h"
#include "../commands/bacon-return-command.h"
#include "../commands/bacon-break-command.h"
#include "../commands/bacon-continue-command.h"
#include "../commands/bacon-bind-command.h"
#include "../commands/bacon-mapfile-command.h"

void
bacon_shell_register_default_builtins (BaconShell *shell)
{
    BaconCommand *cmd;

    /* These every copy of the shell has; what a host adds no other process has. */
    bacon_shell_set_registering_defaults (shell, TRUE);

    cmd = BACON_COMMAND (bacon_cd_command_new ());
    bacon_shell_register_builtin (shell, "cd", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_export_command_new ());
    bacon_shell_register_builtin (shell, "export", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_alias_command_new ());
    bacon_shell_register_builtin (shell, "alias", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_source_command_new ());
    bacon_shell_register_builtin (shell, "source", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_source_command_new ());
    bacon_shell_register_builtin (shell, ".", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_history_command_new ());
    bacon_shell_register_builtin (shell, "history", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_jobs_command_new ());
    bacon_shell_register_builtin (shell, "jobs", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_type_command_new ());
    bacon_shell_register_builtin (shell, "type", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_which_command_new ());
    bacon_shell_register_builtin (shell, "which", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_set_command_new ());
    bacon_shell_register_builtin (shell, "set", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_exit_command_new ());
    bacon_shell_register_builtin (shell, "exit", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_echo_command_new ());
    bacon_shell_register_builtin (shell, "echo", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_printf_command_new ());
    bacon_shell_register_builtin (shell, "printf", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_read_command_new ());
    bacon_shell_register_builtin (shell, "read", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_test_command_new ());
    bacon_shell_register_builtin (shell, "test", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_test_command_new ());
    bacon_shell_register_builtin (shell, "[", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_eval_command_new ());
    bacon_shell_register_builtin (shell, "eval", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_trap_command_new ());
    bacon_shell_register_builtin (shell, "trap", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_wait_command_new ());
    bacon_shell_register_builtin (shell, "wait", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_unalias_command_new ());
    bacon_shell_register_builtin (shell, "unalias", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_umask_command_new ());
    bacon_shell_register_builtin (shell, "umask", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_pwd_command_new ());
    bacon_shell_register_builtin (shell, "pwd", cmd);
    g_object_unref (cmd);

    /* pushd/popd/dirs share one instance so they share the dir stack */
    cmd = BACON_COMMAND (bacon_pushd_command_new ());
    bacon_shell_register_builtin (shell, "pushd", cmd);
    bacon_shell_register_builtin (shell, "popd", cmd);
    bacon_shell_register_builtin (shell, "dirs", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_unset_command_new ());
    bacon_shell_register_builtin (shell, "unset", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_command_command_new ());
    bacon_shell_register_builtin (shell, "command", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_true_command_new ());
    bacon_shell_register_builtin (shell, "true", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_true_command_new ());
    bacon_shell_register_builtin (shell, ":", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_false_command_new ());
    bacon_shell_register_builtin (shell, "false", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_shift_command_new ());
    bacon_shell_register_builtin (shell, "shift", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_exec_command_new ());
    bacon_shell_register_builtin (shell, "exec", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_hash_command_new ());
    bacon_shell_register_builtin (shell, "hash", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_let_command_new ());
    bacon_shell_register_builtin (shell, "let", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_help_command_new ());
    bacon_shell_register_builtin (shell, "help", cmd);
    g_object_unref (cmd);

    /* Job control */
    cmd = BACON_COMMAND (bacon_bg_command_new ());
    bacon_shell_register_builtin (shell, "bg", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_fg_command_new ());
    bacon_shell_register_builtin (shell, "fg", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_kill_command_new ());
    bacon_shell_register_builtin (shell, "kill", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_disown_command_new ());
    bacon_shell_register_builtin (shell, "disown", cmd);
    g_object_unref (cmd);

    /* Variable management */
    cmd = BACON_COMMAND (bacon_declare_command_new ());
    bacon_shell_register_builtin (shell, "declare", cmd);
    bacon_shell_register_builtin (shell, "typeset", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_readonly_command_new ());
    bacon_shell_register_builtin (shell, "readonly", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_local_command_new ());
    bacon_shell_register_builtin (shell, "local", cmd);
    g_object_unref (cmd);

    /* Flow control */
    cmd = BACON_COMMAND (bacon_return_command_new ());
    bacon_shell_register_builtin (shell, "return", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_break_command_new ());
    bacon_shell_register_builtin (shell, "break", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_continue_command_new ());
    bacon_shell_register_builtin (shell, "continue", cmd);
    g_object_unref (cmd);

    /* Readline bindings */
    cmd = BACON_COMMAND (bacon_bind_command_new ());
    bacon_shell_register_builtin (shell, "bind", cmd);
    g_object_unref (cmd);

    /* Misc */
    cmd = BACON_COMMAND (bacon_builtin_command_new ());
    bacon_shell_register_builtin (shell, "builtin", cmd);
    g_object_unref (cmd);

    cmd = BACON_COMMAND (bacon_getopts_command_new ());
    bacon_shell_register_builtin (shell, "getopts", cmd);
    g_object_unref (cmd);

    /* Line-to-array (readarray is an alias for mapfile) */
    cmd = BACON_COMMAND (bacon_mapfile_command_new ());
    bacon_shell_register_builtin (shell, "mapfile", cmd);
    bacon_shell_register_builtin (shell, "readarray", cmd);
    g_object_unref (cmd);

    bacon_shell_set_registering_defaults (shell, FALSE);
}

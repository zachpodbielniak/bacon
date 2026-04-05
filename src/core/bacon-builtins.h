/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-builtins.h - Default builtin registration */

#ifndef BACON_BUILTINS_H
#define BACON_BUILTINS_H

#include <glib.h>
#include "bacon-shell.h"

G_BEGIN_DECLS

/**
 * bacon_shell_register_default_builtins:
 * @shell: a #BaconShell
 *
 * Registers all standard builtins (cd, export, alias, echo, test, set,
 * exit, etc.) with the shell.  Call this after bacon_shell_new() and
 * before bacon_shell_run().
 */
void bacon_shell_register_default_builtins (BaconShell *shell);

G_END_DECLS

#endif /* BACON_BUILTINS_H */

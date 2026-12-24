/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_SHELL_PRIVATE_H
#define BACON_SHELL_PRIVATE_H

#include "bacon-shell.h"

G_BEGIN_DECLS

/*
 * What the parser, the pipeline and the builtins need of the shell and an
 * embedder does not.
 */

/* Runs text nobody typed at the prompt: "!" is an ordinary character. */
G_GNUC_INTERNAL gint bacon_shell_run_script (BaconShell  *self,
                                             const gchar *text);

G_END_DECLS

#endif /* BACON_SHELL_PRIVATE_H */

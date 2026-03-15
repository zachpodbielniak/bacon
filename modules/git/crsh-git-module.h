/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-git-module.h - Git-aware prompt segments and completions */

#ifndef CRSH_GIT_MODULE_H
#define CRSH_GIT_MODULE_H

#define CRSH_COMPILATION
#include <glib-object.h>
#include <module/crsh-module.h>

G_BEGIN_DECLS

#define CRSH_TYPE_GIT_MODULE (crsh_git_module_get_type())

G_DECLARE_FINAL_TYPE(CrshGitModule, crsh_git_module, CRSH, GIT_MODULE, CrshModule)

G_END_DECLS

#endif /* CRSH_GIT_MODULE_H */

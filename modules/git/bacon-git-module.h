/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-git-module.h - Git-aware prompt segments and completions */

#ifndef BACON_GIT_MODULE_H
#define BACON_GIT_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_GIT_MODULE (bacon_git_module_get_type())

G_DECLARE_FINAL_TYPE(BaconGitModule, bacon_git_module, BACON, GIT_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_GIT_MODULE_H */

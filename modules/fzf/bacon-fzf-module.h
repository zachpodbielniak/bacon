/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-fzf-module.h - Fuzzy finder integration */

#ifndef BACON_FZF_MODULE_H
#define BACON_FZF_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_FZF_MODULE (bacon_fzf_module_get_type())

G_DECLARE_FINAL_TYPE(BaconFzfModule, bacon_fzf_module, BACON, FZF_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_FZF_MODULE_H */

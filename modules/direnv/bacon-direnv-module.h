/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-direnv-module.h - Auto-load .envrc on directory change */

#ifndef BACON_DIRENV_MODULE_H
#define BACON_DIRENV_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_DIRENV_MODULE (bacon_direnv_module_get_type())

G_DECLARE_FINAL_TYPE(BaconDirenvModule, bacon_direnv_module, BACON, DIRENV_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_DIRENV_MODULE_H */

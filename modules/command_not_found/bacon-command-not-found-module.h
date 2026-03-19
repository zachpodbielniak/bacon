/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command-not-found-module.h - Package manager suggestions for missing commands */

#ifndef BACON_COMMAND_NOT_FOUND_MODULE_H
#define BACON_COMMAND_NOT_FOUND_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_COMMAND_NOT_FOUND_MODULE (bacon_command_not_found_module_get_type())

G_DECLARE_FINAL_TYPE(BaconCommandNotFoundModule, bacon_command_not_found_module, BACON, COMMAND_NOT_FOUND_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_COMMAND_NOT_FOUND_MODULE_H */

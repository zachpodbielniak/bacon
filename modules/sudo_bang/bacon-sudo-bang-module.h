/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-sudo-bang-module.h - Escape+Escape to prepend/toggle sudo */

#ifndef BACON_SUDO_BANG_MODULE_H
#define BACON_SUDO_BANG_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_SUDO_BANG_MODULE (bacon_sudo_bang_module_get_type())

G_DECLARE_FINAL_TYPE(BaconSudoBangModule, bacon_sudo_bang_module, BACON, SUDO_BANG_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_SUDO_BANG_MODULE_H */

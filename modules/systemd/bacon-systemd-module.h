/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-systemd-module.h - Systemd integration */

#ifndef BACON_SYSTEMD_MODULE_H
#define BACON_SYSTEMD_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_SYSTEMD_MODULE (bacon_systemd_module_get_type())

G_DECLARE_FINAL_TYPE(BaconSystemdModule, bacon_systemd_module, BACON, SYSTEMD_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_SYSTEMD_MODULE_H */

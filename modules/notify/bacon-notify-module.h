/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-notify-module.h - Desktop notification for long commands */

#ifndef BACON_NOTIFY_MODULE_H
#define BACON_NOTIFY_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_NOTIFY_MODULE (bacon_notify_module_get_type())

G_DECLARE_FINAL_TYPE(BaconNotifyModule, bacon_notify_module, BACON, NOTIFY_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_NOTIFY_MODULE_H */

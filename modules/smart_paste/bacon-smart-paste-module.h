/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-smart-paste-module.h - Multi-line paste detection and confirmation */

#ifndef BACON_SMART_PASTE_MODULE_H
#define BACON_SMART_PASTE_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_SMART_PASTE_MODULE (bacon_smart_paste_module_get_type())

G_DECLARE_FINAL_TYPE(BaconSmartPasteModule, bacon_smart_paste_module, BACON, SMART_PASTE_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_SMART_PASTE_MODULE_H */

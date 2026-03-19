/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-clipboard-module.h - Pipeline clipboard integration */

#ifndef BACON_CLIPBOARD_MODULE_H
#define BACON_CLIPBOARD_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_CLIPBOARD_MODULE (bacon_clipboard_module_get_type())

G_DECLARE_FINAL_TYPE(BaconClipboardModule, bacon_clipboard_module, BACON, CLIPBOARD_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_CLIPBOARD_MODULE_H */

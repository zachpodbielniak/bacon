/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-gobject-inspector-module.h - GObject introspection helper */

#ifndef BACON_GOBJECT_INSPECTOR_MODULE_H
#define BACON_GOBJECT_INSPECTOR_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_GOBJECT_INSPECTOR_MODULE (bacon_gobject_inspector_module_get_type())

G_DECLARE_FINAL_TYPE(BaconGobjectInspectorModule, bacon_gobject_inspector_module, BACON, GOBJECT_INSPECTOR_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_GOBJECT_INSPECTOR_MODULE_H */

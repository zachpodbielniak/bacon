/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipelog-module.h - Pipeline logging and analytics */

#ifndef BACON_PIPELOG_MODULE_H
#define BACON_PIPELOG_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_PIPELOG_MODULE (bacon_pipelog_module_get_type())

G_DECLARE_FINAL_TYPE(BaconPipelogModule, bacon_pipelog_module, BACON, PIPELOG_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_PIPELOG_MODULE_H */

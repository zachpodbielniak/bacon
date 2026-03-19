/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-autosuggestions-module.h - Fish-style autosuggestions */

#ifndef BACON_AUTOSUGGESTIONS_MODULE_H
#define BACON_AUTOSUGGESTIONS_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_AUTOSUGGESTIONS_MODULE (bacon_autosuggestions_module_get_type())

G_DECLARE_FINAL_TYPE(BaconAutosuggestionsModule, bacon_autosuggestions_module, BACON, AUTOSUGGESTIONS_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_AUTOSUGGESTIONS_MODULE_H */

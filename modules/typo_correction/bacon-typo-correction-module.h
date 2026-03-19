/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-typo-correction-module.h - "Did you mean...?" typo suggestions */

#ifndef BACON_TYPO_CORRECTION_MODULE_H
#define BACON_TYPO_CORRECTION_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_TYPO_CORRECTION_MODULE (bacon_typo_correction_module_get_type())

G_DECLARE_FINAL_TYPE(BaconTypoCorrectionModule, bacon_typo_correction_module, BACON, TYPO_CORRECTION_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_TYPO_CORRECTION_MODULE_H */

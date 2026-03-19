/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-timer-module.h - Command execution timer with prompt display */

#ifndef BACON_TIMER_MODULE_H
#define BACON_TIMER_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_TIMER_MODULE (bacon_timer_module_get_type())

G_DECLARE_FINAL_TYPE(BaconTimerModule, bacon_timer_module, BACON, TIMER_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_TIMER_MODULE_H */

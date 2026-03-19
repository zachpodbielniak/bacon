/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-inotify-watch-module.h - File watcher builtin */

#ifndef BACON_INOTIFY_WATCH_MODULE_H
#define BACON_INOTIFY_WATCH_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_INOTIFY_WATCH_MODULE (bacon_inotify_watch_module_get_type())

G_DECLARE_FINAL_TYPE(BaconInotifyWatchModule, bacon_inotify_watch_module, BACON, INOTIFY_WATCH_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_INOTIFY_WATCH_MODULE_H */

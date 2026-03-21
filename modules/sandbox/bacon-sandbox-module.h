/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-sandbox-module.h - Sandboxed command execution via Linux namespaces */

#ifndef BACON_SANDBOX_MODULE_H
#define BACON_SANDBOX_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_SANDBOX_MODULE (bacon_sandbox_module_get_type())

G_DECLARE_FINAL_TYPE(BaconSandboxModule, bacon_sandbox_module, BACON, SANDBOX_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_SANDBOX_MODULE_H */

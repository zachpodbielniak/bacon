/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-http-client-module.h - Built-in HTTP client using libsoup3 */

#ifndef BACON_HTTP_CLIENT_MODULE_H
#define BACON_HTTP_CLIENT_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_HTTP_CLIENT_MODULE (bacon_http_client_module_get_type())

G_DECLARE_FINAL_TYPE(BaconHttpClientModule, bacon_http_client_module, BACON, HTTP_CLIENT_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_HTTP_CLIENT_MODULE_H */

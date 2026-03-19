/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-syntax-highlight-module.h - Command syntax highlighting */

#ifndef BACON_SYNTAX_HIGHLIGHT_MODULE_H
#define BACON_SYNTAX_HIGHLIGHT_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_SYNTAX_HIGHLIGHT_MODULE (bacon_syntax_highlight_module_get_type())

G_DECLARE_FINAL_TYPE(BaconSyntaxHighlightModule, bacon_syntax_highlight_module, BACON, SYNTAX_HIGHLIGHT_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_SYNTAX_HIGHLIGHT_MODULE_H */

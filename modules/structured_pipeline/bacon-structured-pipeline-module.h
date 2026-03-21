/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-structured-pipeline-module.h - Typed GVariant pipeline builtins */

#ifndef BACON_STRUCTURED_PIPELINE_MODULE_H
#define BACON_STRUCTURED_PIPELINE_MODULE_H

#define BACON_COMPILATION
#include <glib-object.h>
#include <module/bacon-module.h>

G_BEGIN_DECLS

#define BACON_TYPE_STRUCTURED_PIPELINE_MODULE (bacon_structured_pipeline_module_get_type())

G_DECLARE_FINAL_TYPE(BaconStructuredPipelineModule, bacon_structured_pipeline_module, BACON, STRUCTURED_PIPELINE_MODULE, BaconModule)

G_END_DECLS

#endif /* BACON_STRUCTURED_PIPELINE_MODULE_H */

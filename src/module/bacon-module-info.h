/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module-info.h - Boxed type for module metadata */

#ifndef BACON_MODULE_INFO_H
#define BACON_MODULE_INFO_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_MODULE_INFO (bacon_module_info_get_type())

/**
 * BaconModuleInfo:
 * @name: the module's short name (e.g. "git-prompt")
 * @description: a human-readable description of the module
 * @version: the module's version string (e.g. "0.1.0")
 * @author: the module's author
 *
 * A boxed type that carries metadata about a #BaconModule.  Modules
 * return this from their registration function so the module manager
 * can display information about loaded modules without activating
 * them.
 */
typedef struct _BaconModuleInfo BaconModuleInfo;

struct _BaconModuleInfo
{
    gchar *name;
    gchar *description;
    gchar *version;
    gchar *author;
};

/**
 * bacon_module_info_get_type:
 *
 * Retrieves the #GType for #BaconModuleInfo.
 *
 * Returns: the #GType
 */
GType bacon_module_info_get_type (void) G_GNUC_CONST;

/**
 * bacon_module_info_new:
 * @name: the module name
 * @description: the module description
 * @version: the module version string
 * @author: the module author
 *
 * Creates a new #BaconModuleInfo with copies of the given strings.
 *
 * Returns: (transfer full): a newly allocated #BaconModuleInfo.
 *          Free with bacon_module_info_free().
 */
BaconModuleInfo *bacon_module_info_new (const gchar *name,
                                      const gchar *description,
                                      const gchar *version,
                                      const gchar *author);

/**
 * bacon_module_info_copy:
 * @info: a #BaconModuleInfo
 *
 * Creates a deep copy of @info.
 *
 * Returns: (transfer full): a newly allocated copy.
 *          Free with bacon_module_info_free().
 */
BaconModuleInfo *bacon_module_info_copy (const BaconModuleInfo *info);

/**
 * bacon_module_info_free:
 * @info: (nullable): a #BaconModuleInfo, or %NULL
 *
 * Frees @info and all its string members.  Does nothing if @info
 * is %NULL.
 */
void bacon_module_info_free (BaconModuleInfo *info);

/**
 * bacon_module_info_get_name:
 * @info: a #BaconModuleInfo
 *
 * Returns the module name.
 *
 * Returns: (transfer none): the name string
 */
const gchar *bacon_module_info_get_name (const BaconModuleInfo *info);

/**
 * bacon_module_info_get_description:
 * @info: a #BaconModuleInfo
 *
 * Returns the module description.
 *
 * Returns: (transfer none): the description string
 */
const gchar *bacon_module_info_get_description (const BaconModuleInfo *info);

/**
 * bacon_module_info_get_version:
 * @info: a #BaconModuleInfo
 *
 * Returns the module version string.
 *
 * Returns: (transfer none): the version string
 */
const gchar *bacon_module_info_get_version (const BaconModuleInfo *info);

/**
 * bacon_module_info_get_author:
 * @info: a #BaconModuleInfo
 *
 * Returns the module author.
 *
 * Returns: (transfer none): the author string
 */
const gchar *bacon_module_info_get_author (const BaconModuleInfo *info);

G_END_DECLS

#endif /* BACON_MODULE_INFO_H */

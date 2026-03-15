/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module-info.h - Boxed type for module metadata */

#ifndef CRSH_MODULE_INFO_H
#define CRSH_MODULE_INFO_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_MODULE_INFO (crsh_module_info_get_type())

/**
 * CrshModuleInfo:
 * @name: the module's short name (e.g. "git-prompt")
 * @description: a human-readable description of the module
 * @version: the module's version string (e.g. "0.1.0")
 * @author: the module's author
 *
 * A boxed type that carries metadata about a #CrshModule.  Modules
 * return this from their registration function so the module manager
 * can display information about loaded modules without activating
 * them.
 */
typedef struct _CrshModuleInfo CrshModuleInfo;

struct _CrshModuleInfo
{
    gchar *name;
    gchar *description;
    gchar *version;
    gchar *author;
};

/**
 * crsh_module_info_get_type:
 *
 * Retrieves the #GType for #CrshModuleInfo.
 *
 * Returns: the #GType
 */
GType crsh_module_info_get_type (void) G_GNUC_CONST;

/**
 * crsh_module_info_new:
 * @name: the module name
 * @description: the module description
 * @version: the module version string
 * @author: the module author
 *
 * Creates a new #CrshModuleInfo with copies of the given strings.
 *
 * Returns: (transfer full): a newly allocated #CrshModuleInfo.
 *          Free with crsh_module_info_free().
 */
CrshModuleInfo *crsh_module_info_new (const gchar *name,
                                      const gchar *description,
                                      const gchar *version,
                                      const gchar *author);

/**
 * crsh_module_info_copy:
 * @info: a #CrshModuleInfo
 *
 * Creates a deep copy of @info.
 *
 * Returns: (transfer full): a newly allocated copy.
 *          Free with crsh_module_info_free().
 */
CrshModuleInfo *crsh_module_info_copy (const CrshModuleInfo *info);

/**
 * crsh_module_info_free:
 * @info: (nullable): a #CrshModuleInfo, or %NULL
 *
 * Frees @info and all its string members.  Does nothing if @info
 * is %NULL.
 */
void crsh_module_info_free (CrshModuleInfo *info);

/**
 * crsh_module_info_get_name:
 * @info: a #CrshModuleInfo
 *
 * Returns the module name.
 *
 * Returns: (transfer none): the name string
 */
const gchar *crsh_module_info_get_name (const CrshModuleInfo *info);

/**
 * crsh_module_info_get_description:
 * @info: a #CrshModuleInfo
 *
 * Returns the module description.
 *
 * Returns: (transfer none): the description string
 */
const gchar *crsh_module_info_get_description (const CrshModuleInfo *info);

/**
 * crsh_module_info_get_version:
 * @info: a #CrshModuleInfo
 *
 * Returns the module version string.
 *
 * Returns: (transfer none): the version string
 */
const gchar *crsh_module_info_get_version (const CrshModuleInfo *info);

/**
 * crsh_module_info_get_author:
 * @info: a #CrshModuleInfo
 *
 * Returns the module author.
 *
 * Returns: (transfer none): the author string
 */
const gchar *crsh_module_info_get_author (const CrshModuleInfo *info);

G_END_DECLS

#endif /* CRSH_MODULE_INFO_H */

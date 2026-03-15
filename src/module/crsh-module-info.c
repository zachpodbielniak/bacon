/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module-info.c - CrshModuleInfo boxed type implementation */

#define CRSH_COMPILATION
#include "crsh-module-info.h"

/**
 * SECTION:crsh-module-info
 * @title: CrshModuleInfo
 * @short_description: Metadata descriptor for shell modules
 *
 * #CrshModuleInfo is a simple boxed type that carries a module's
 * name, description, version, and author.  It is returned by the
 * module registration function exported from shared-library modules
 * so the #CrshModuleManager can inspect module metadata without
 * activating the module.
 *
 * The type is registered as a %G_TYPE_BOXED with copy and free
 * functions, making it safe to store in #GValue containers.
 */

G_DEFINE_BOXED_TYPE(CrshModuleInfo,
                    crsh_module_info,
                    crsh_module_info_copy,
                    crsh_module_info_free)

CrshModuleInfo *
crsh_module_info_new(
    const gchar *name,
    const gchar *description,
    const gchar *version,
    const gchar *author
){
    CrshModuleInfo *info;

    info = g_slice_new0(CrshModuleInfo);
    info->name        = g_strdup(name);
    info->description = g_strdup(description);
    info->version     = g_strdup(version);
    info->author      = g_strdup(author);

    return info;
}

CrshModuleInfo *
crsh_module_info_copy(
    const CrshModuleInfo *info
){
    if (info == NULL)
        return NULL;

    return crsh_module_info_new(info->name,
                                info->description,
                                info->version,
                                info->author);
}

void
crsh_module_info_free(
    CrshModuleInfo *info
){
    if (info == NULL)
        return;

    g_free(info->name);
    g_free(info->description);
    g_free(info->version);
    g_free(info->author);
    g_slice_free(CrshModuleInfo, info);
}

const gchar *
crsh_module_info_get_name(
    const CrshModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->name;
}

const gchar *
crsh_module_info_get_description(
    const CrshModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->description;
}

const gchar *
crsh_module_info_get_version(
    const CrshModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->version;
}

const gchar *
crsh_module_info_get_author(
    const CrshModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->author;
}

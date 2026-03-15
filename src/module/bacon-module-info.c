/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module-info.c - BaconModuleInfo boxed type implementation */

#define BACON_COMPILATION
#include "bacon-module-info.h"

/**
 * SECTION:bacon-module-info
 * @title: BaconModuleInfo
 * @short_description: Metadata descriptor for shell modules
 *
 * #BaconModuleInfo is a simple boxed type that carries a module's
 * name, description, version, and author.  It is returned by the
 * module registration function exported from shared-library modules
 * so the #BaconModuleManager can inspect module metadata without
 * activating the module.
 *
 * The type is registered as a %G_TYPE_BOXED with copy and free
 * functions, making it safe to store in #GValue containers.
 */

G_DEFINE_BOXED_TYPE(BaconModuleInfo,
                    bacon_module_info,
                    bacon_module_info_copy,
                    bacon_module_info_free)

BaconModuleInfo *
bacon_module_info_new(
    const gchar *name,
    const gchar *description,
    const gchar *version,
    const gchar *author
){
    BaconModuleInfo *info;

    info = g_slice_new0(BaconModuleInfo);
    info->name        = g_strdup(name);
    info->description = g_strdup(description);
    info->version     = g_strdup(version);
    info->author      = g_strdup(author);

    return info;
}

BaconModuleInfo *
bacon_module_info_copy(
    const BaconModuleInfo *info
){
    if (info == NULL)
        return NULL;

    return bacon_module_info_new(info->name,
                                info->description,
                                info->version,
                                info->author);
}

void
bacon_module_info_free(
    BaconModuleInfo *info
){
    if (info == NULL)
        return;

    g_free(info->name);
    g_free(info->description);
    g_free(info->version);
    g_free(info->author);
    g_slice_free(BaconModuleInfo, info);
}

const gchar *
bacon_module_info_get_name(
    const BaconModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->name;
}

const gchar *
bacon_module_info_get_description(
    const BaconModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->description;
}

const gchar *
bacon_module_info_get_version(
    const BaconModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->version;
}

const gchar *
bacon_module_info_get_author(
    const BaconModuleInfo *info
){
    g_return_val_if_fail(info != NULL, NULL);
    return info->author;
}

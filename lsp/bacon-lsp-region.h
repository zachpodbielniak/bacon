/*
 * bacon-lsp-region.h - Language region in a bacon document
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_LSP_REGION_H
#define BACON_LSP_REGION_H

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_LSP_REGION (bacon_lsp_region_get_type())

GType bacon_lsp_region_get_type (void) G_GNUC_CONST;

typedef enum
{
    BACON_LSP_LANG_C,
    BACON_LSP_LANG_SHELL,
    BACON_LSP_LANG_COMMENT,
    BACON_LSP_LANG_PREPROCESSOR
} BaconLspLanguage;

typedef struct _BaconLspRegion
{
    BaconLspLanguage  language;
    guint             start_line;   /* 0-based */
    guint             start_col;
    guint             end_line;
    guint             end_col;
    gchar            *text;
    guint             group_index;  /* which C accumulation group */
} BaconLspRegion;

BaconLspRegion *bacon_lsp_region_new   (BaconLspLanguage  language,
                                        guint             start_line,
                                        guint             start_col,
                                        guint             end_line,
                                        guint             end_col,
                                        const gchar      *text,
                                        guint             group_index);
BaconLspRegion *bacon_lsp_region_copy  (const BaconLspRegion *region);
void            bacon_lsp_region_free  (BaconLspRegion *region);

G_END_DECLS

#endif /* BACON_LSP_REGION_H */

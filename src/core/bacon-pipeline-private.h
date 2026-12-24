/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_PIPELINE_PRIVATE_H
#define BACON_PIPELINE_PRIVATE_H

#include "bacon-pipeline-stage.h"

G_BEGIN_DECLS

/* A stage whose only argument is source for a copy of the shell to run: a
 * loop or a group has no program that stands for it. */
G_GNUC_INTERNAL BaconPipelineStage *bacon_pipeline_stage_new_source (const gchar *source);

G_GNUC_INTERNAL gboolean bacon_pipeline_stage_is_source (BaconPipelineStage *self);

/* The redirections of @stage for what runs in this process. */
G_GNUC_INTERNAL gboolean bacon_pipeline_stage_redirect (BaconPipelineStage *stage,
                                                        int               **saved_fds,
                                                        guint              *n_saved);

G_GNUC_INTERNAL void bacon_pipeline_stage_restore (int   *saved_fds,
                                                   guint  n_saved);

G_END_DECLS

#endif /* BACON_PIPELINE_PRIVATE_H */

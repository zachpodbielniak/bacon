/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-pipeline-stage.c - A single command in a pipeline */

#define CRSH_COMPILATION
#include "crsh-pipeline-stage.h"
#include "../interfaces/crsh-executable.h"
#include "../boxed/crsh-redirection.h"

#include <string.h>

/**
 * SECTION:crsh-pipeline-stage
 * @title: CrshPipelineStage
 * @short_description: A single command in a pipeline
 *
 * #CrshPipelineStage represents one command (with its arguments and
 * redirections) in a pipeline chain.  Multiple stages are composed
 * into a #CrshPipeline.
 */

typedef struct _CrshPipelineStagePrivate CrshPipelineStagePrivate;

struct _CrshPipelineStagePrivate
{
    GPtrArray      *argv;          /* (element-type gchar*) */
    GPtrArray      *redirections;  /* (element-type CrshRedirection*) */
    CrshExecutable *executable;    /* resolved command (nullable) */
};

struct _CrshPipelineStage
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(CrshPipelineStage, crsh_pipeline_stage, G_TYPE_OBJECT)

static void
crsh_pipeline_stage_dispose(GObject *object)
{
    CrshPipelineStagePrivate *priv;

    priv = crsh_pipeline_stage_get_instance_private(CRSH_PIPELINE_STAGE(object));

    g_clear_object(&priv->executable);

    G_OBJECT_CLASS(crsh_pipeline_stage_parent_class)->dispose(object);
}

static void
crsh_pipeline_stage_finalize(GObject *object)
{
    CrshPipelineStagePrivate *priv;

    priv = crsh_pipeline_stage_get_instance_private(CRSH_PIPELINE_STAGE(object));

    g_ptr_array_unref(priv->argv);
    g_ptr_array_unref(priv->redirections);

    G_OBJECT_CLASS(crsh_pipeline_stage_parent_class)->finalize(object);
}

static void
crsh_pipeline_stage_class_init(CrshPipelineStageClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = crsh_pipeline_stage_dispose;
    object_class->finalize = crsh_pipeline_stage_finalize;
}

static void
crsh_pipeline_stage_init(CrshPipelineStage *self)
{
    CrshPipelineStagePrivate *priv;

    priv = crsh_pipeline_stage_get_instance_private(self);

    priv->argv = g_ptr_array_new_with_free_func(g_free);
    priv->redirections = g_ptr_array_new_with_free_func(
        (GDestroyNotify)crsh_redirection_free);
    priv->executable = NULL;
}

CrshPipelineStage *
crsh_pipeline_stage_new(GPtrArray *argv)
{
    CrshPipelineStage *self;
    CrshPipelineStagePrivate *priv;
    guint i;

    g_return_val_if_fail(argv != NULL, NULL);
    g_return_val_if_fail(argv->len > 0, NULL);

    self = g_object_new(CRSH_TYPE_PIPELINE_STAGE, NULL);
    priv = crsh_pipeline_stage_get_instance_private(self);

    /* Copy the argument vector */
    for (i = 0; i < argv->len; i++) {
        const gchar *arg;

        arg = g_ptr_array_index(argv, i);
        g_ptr_array_add(priv->argv, g_strdup(arg));
    }

    return self;
}

void
crsh_pipeline_stage_add_redirection(CrshPipelineStage *self,
                                     CrshRedirection   *redir)
{
    CrshPipelineStagePrivate *priv;

    g_return_if_fail(CRSH_IS_PIPELINE_STAGE(self));
    g_return_if_fail(redir != NULL);

    priv = crsh_pipeline_stage_get_instance_private(self);

    g_ptr_array_add(priv->redirections, crsh_redirection_copy(redir));
}

void
crsh_pipeline_stage_set_executable(CrshPipelineStage *self,
                                    CrshExecutable    *executable)
{
    CrshPipelineStagePrivate *priv;

    g_return_if_fail(CRSH_IS_PIPELINE_STAGE(self));

    priv = crsh_pipeline_stage_get_instance_private(self);

    g_set_object(&priv->executable, executable);
}

GPtrArray *
crsh_pipeline_stage_get_argv(CrshPipelineStage *self)
{
    CrshPipelineStagePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE_STAGE(self), NULL);

    priv = crsh_pipeline_stage_get_instance_private(self);

    return priv->argv;
}

CrshExecutable *
crsh_pipeline_stage_get_executable(CrshPipelineStage *self)
{
    CrshPipelineStagePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE_STAGE(self), NULL);

    priv = crsh_pipeline_stage_get_instance_private(self);

    return priv->executable;
}

GPtrArray *
crsh_pipeline_stage_get_redirections(CrshPipelineStage *self)
{
    CrshPipelineStagePrivate *priv;

    g_return_val_if_fail(CRSH_IS_PIPELINE_STAGE(self), NULL);

    priv = crsh_pipeline_stage_get_instance_private(self);

    return priv->redirections;
}

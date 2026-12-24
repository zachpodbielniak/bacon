/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipeline-stage.c - A single command in a pipeline */

#define BACON_COMPILATION
#include "bacon-pipeline-stage.h"
#include "bacon-pipeline-private.h"
#include "../interfaces/bacon-executable.h"
#include "../boxed/bacon-redirection.h"

#include <string.h>

/**
 * SECTION:bacon-pipeline-stage
 * @title: BaconPipelineStage
 * @short_description: A single command in a pipeline
 *
 * #BaconPipelineStage represents one command (with its arguments and
 * redirections) in a pipeline chain.  Multiple stages are composed
 * into a #BaconPipeline.
 */

typedef struct _BaconPipelineStagePrivate BaconPipelineStagePrivate;

struct _BaconPipelineStagePrivate
{
    GPtrArray      *argv;          /* (element-type gchar*) */
    GPtrArray      *redirections;  /* (element-type BaconRedirection*) */
    BaconExecutable *executable;    /* resolved command (nullable) */
	gboolean         source;       /* argv is one text for the shell */
};

struct _BaconPipelineStage
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconPipelineStage, bacon_pipeline_stage, G_TYPE_OBJECT)

static void
bacon_pipeline_stage_dispose(GObject *object)
{
    BaconPipelineStagePrivate *priv;

    priv = bacon_pipeline_stage_get_instance_private(BACON_PIPELINE_STAGE(object));

    g_clear_object(&priv->executable);

    G_OBJECT_CLASS(bacon_pipeline_stage_parent_class)->dispose(object);
}

static void
bacon_pipeline_stage_finalize(GObject *object)
{
    BaconPipelineStagePrivate *priv;

    priv = bacon_pipeline_stage_get_instance_private(BACON_PIPELINE_STAGE(object));

    g_ptr_array_unref(priv->argv);
    g_ptr_array_unref(priv->redirections);

    G_OBJECT_CLASS(bacon_pipeline_stage_parent_class)->finalize(object);
}

static void
bacon_pipeline_stage_class_init(BaconPipelineStageClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = bacon_pipeline_stage_dispose;
    object_class->finalize = bacon_pipeline_stage_finalize;
}

static void
bacon_pipeline_stage_init(BaconPipelineStage *self)
{
    BaconPipelineStagePrivate *priv;

    priv = bacon_pipeline_stage_get_instance_private(self);

    priv->argv = g_ptr_array_new_with_free_func(g_free);
    priv->redirections = g_ptr_array_new_with_free_func(
        (GDestroyNotify)bacon_redirection_free);
    priv->executable = NULL;
}

BaconPipelineStage *
bacon_pipeline_stage_new(GPtrArray *argv)
{
    BaconPipelineStage *self;
    BaconPipelineStagePrivate *priv;
    guint i;

    g_return_val_if_fail(argv != NULL, NULL);
    g_return_val_if_fail(argv->len > 0, NULL);

    self = g_object_new(BACON_TYPE_PIPELINE_STAGE, NULL);
    priv = bacon_pipeline_stage_get_instance_private(self);

    /* Copy the argument vector */
    for (i = 0; i < argv->len; i++) {
        const gchar *arg;

        arg = g_ptr_array_index(argv, i);
        g_ptr_array_add(priv->argv, g_strdup(arg));
    }

    return self;
}

void
bacon_pipeline_stage_add_redirection(BaconPipelineStage *self,
                                     BaconRedirection   *redir)
{
    BaconPipelineStagePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE_STAGE(self));
    g_return_if_fail(redir != NULL);

    priv = bacon_pipeline_stage_get_instance_private(self);

    g_ptr_array_add(priv->redirections, bacon_redirection_copy(redir));
}

void
bacon_pipeline_stage_set_executable(BaconPipelineStage *self,
                                    BaconExecutable    *executable)
{
    BaconPipelineStagePrivate *priv;

    g_return_if_fail(BACON_IS_PIPELINE_STAGE(self));

    priv = bacon_pipeline_stage_get_instance_private(self);

    g_set_object(&priv->executable, executable);
}

GPtrArray *
bacon_pipeline_stage_get_argv(BaconPipelineStage *self)
{
    BaconPipelineStagePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE_STAGE(self), NULL);

    priv = bacon_pipeline_stage_get_instance_private(self);

    return priv->argv;
}

BaconExecutable *
bacon_pipeline_stage_get_executable(BaconPipelineStage *self)
{
    BaconPipelineStagePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE_STAGE(self), NULL);

    priv = bacon_pipeline_stage_get_instance_private(self);

    return priv->executable;
}

GPtrArray *
bacon_pipeline_stage_get_redirections(BaconPipelineStage *self)
{
    BaconPipelineStagePrivate *priv;

    g_return_val_if_fail(BACON_IS_PIPELINE_STAGE(self), NULL);

    priv = bacon_pipeline_stage_get_instance_private(self);

    return priv->redirections;
}

/*
 * bacon_pipeline_stage_new_source:
 * @source: shell source
 *
 * Returns: (transfer full): a stage that a copy of the shell runs
 */
BaconPipelineStage *
bacon_pipeline_stage_new_source(const gchar *source)
{
	g_autoptr(GPtrArray) argv = g_ptr_array_new();
	BaconPipelineStage *self;
	BaconPipelineStagePrivate *priv;

	g_ptr_array_add(argv, (gpointer)source);
	self = bacon_pipeline_stage_new(argv);
	priv = bacon_pipeline_stage_get_instance_private(self);
	priv->source = TRUE;
	return self;
}

gboolean
bacon_pipeline_stage_is_source(BaconPipelineStage *self)
{
	BaconPipelineStagePrivate *priv = bacon_pipeline_stage_get_instance_private(self);

	return priv->source;
}

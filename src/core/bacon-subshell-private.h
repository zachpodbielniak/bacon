/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_SUBSHELL_PRIVATE_H
#define BACON_SUBSHELL_PRIVATE_H

#include "bacon-child-private.h"
#include "bacon-environment.h"
#include "bacon-pipeline.h"
#include "bacon-pipeline-stage.h"

G_BEGIN_DECLS

/*
 * A copy of the shell is a fork that goes on running it.  In a process with
 * threads that can wait for ever for a lock another thread held at the fork,
 * so there the copy is the bacon program, started anew and handed the state.
 */

/* Where a module was loaded from; one the host registered has none. */
#define BACON_MODULE_PATH_KEY "bacon-module-path"

/* What the copy is to run. */
typedef enum {
	BACON_SUBSHELL_STAGE,    /* one stage, whose redirections the child makes */
	BACON_SUBSHELL_PIPELINE  /* a pipeline, with its redirections */
} BaconSubshellKind;

/*
 * Makes @child run @stages (element-type BaconPipelineStage) in a copy of
 * @shell with @flags.  Returns: %FALSE if there is no program to do it, or
 * @shell has something no other process can have.
 */
G_GNUC_INTERNAL gboolean bacon_subshell_prepare (BaconChild        *child,
                                                 BaconShell        *shell,
                                                 BaconSubshellKind  kind,
                                                 GPtrArray         *stages,
                                                 BaconFlags         flags);

/* `bacon --subshell FD`; not internal, for main() may use the shared library. */
gint bacon_subshell_main (const gchar *descriptor);

/* The answer to `bacon --subshell-protocol`, changed with what is handed over
 * and with what a host may ask of the program: 2 has --no-modules. */
#define BACON_SUBSHELL_PROTOCOL "bacon-subshell 3"

/* The state of the shell and of its environment; NULL if it cannot be moved. */
G_GNUC_INTERNAL GVariant *bacon_shell_save_state (BaconShell *self);
G_GNUC_INTERNAL void      bacon_shell_restore_state (BaconShell *self,
                                                     GVariant   *state);
G_GNUC_INTERNAL GVariant *bacon_environment_save_state (BaconEnvironment *self);
G_GNUC_INTERNAL void      bacon_environment_restore_state (BaconEnvironment *self,
                                                           GVariant         *state);

/* Runs a stage of the shell's own in this process, which is a copy already. */
G_GNUC_INTERNAL gint bacon_pipeline_stage_run_in_child (BaconPipelineStage *stage,
                                                        BaconShell         *shell);

/* Tables of byte strings: a value may be in no character set at all. */
G_GNUC_INTERNAL GVariant *bacon_state_from_table (GHashTable *table);
G_GNUC_INTERNAL void      bacon_state_to_table (GVariant   *state,
                                                GHashTable *table);
G_GNUC_INTERNAL GVariant *bacon_state_from_names (GHashTable *table);
G_GNUC_INTERNAL void      bacon_state_to_names (GVariant   *state,
                                                GHashTable *table);

G_END_DECLS

#endif /* BACON_SUBSHELL_PRIVATE_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-subshell.c - a copy of the shell in a program started anew */

#define _GNU_SOURCE
#define BACON_COMPILATION
#include "bacon-subshell-private.h"
#include "bacon-builtins.h"
#include "bacon-shell-private.h"
#include "bacon-pipeline-private.h"
#include "../boxed/bacon-redirection.h"

#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define STAGE_TYPE  "(bbaaya(iiayb))"
#define STATE_TYPE  "(suba" STAGE_TYPE "vv)"

/* ---- The program ---- */

static GMutex program_lock;
static gchar *program_named;    /* by bacon_shell_set_program() */
static gchar *program_found;
static gboolean program_sought;

void
bacon_shell_set_program(const gchar *path)
{
	g_mutex_lock(&program_lock);
	g_free(program_named);
	program_named = g_strdup(path);
	g_clear_pointer(&program_found, g_free);
	program_sought = FALSE;
	g_mutex_unlock(&program_lock);
}

/* An older bacon refuses the option, and another program says something else. */
static gboolean
speaks_protocol(const gchar *path)
{
	g_autofree gchar *output = NULL;
	gchar *argv[] = { (gchar *)path, (gchar *)"--subshell-protocol", NULL };
	gint status;

	return g_file_test(path, G_FILE_TEST_IS_EXECUTABLE) &&
	       g_spawn_sync(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
	                    &output, NULL, &status, NULL) &&
	       status == 0 && g_strcmp0(output, BACON_SUBSHELL_PROTOCOL "\n") == 0;
}

/*
 * bacon_shell_get_program:
 *
 * The one the host named, or else the one beside this library, the one
 * installed with it and the one on the PATH of this process.
 *
 * Returns: (transfer full) (nullable): a bacon that can take the state
 */
gchar *
bacon_shell_get_program(void)
{
	gchar *path;

	g_mutex_lock(&program_lock);
	if (!program_sought) {
		gchar *candidates[4] = { NULL, NULL, NULL, NULL };
		guint n = 0;
		guint i;

		if (program_named != NULL) {
			candidates[n++] = g_strdup(program_named);
		} else {
			Dl_info library;

			if (dladdr((gconstpointer)&program_lock, &library) != 0 &&
			    library.dli_fname != NULL) {
				g_autofree gchar *directory = g_path_get_dirname(library.dli_fname);

				candidates[n++] = g_build_filename(directory, "bacon", NULL);
			}
			candidates[n++] = g_build_filename(BACON_BINDIR, "bacon", NULL);
			candidates[n++] = g_find_program_in_path("bacon");
		}
		for (i = 0; i < n; i++) {
			if (program_found == NULL && candidates[i] != NULL &&
			    speaks_protocol(candidates[i]))
				program_found = g_canonicalize_filename(candidates[i], NULL);
			g_free(candidates[i]);
		}
		program_sought = TRUE;
	}
	path = g_strdup(program_found);
	g_mutex_unlock(&program_lock);
	return path;
}

/* ---- Tables ---- */

GVariant *
bacon_state_from_table(GHashTable *table)
{
	GVariantBuilder builder;
	GHashTableIter iter;
	gpointer key;
	gpointer value;

	g_variant_builder_init(&builder, G_VARIANT_TYPE("a(ayay)"));
	g_hash_table_iter_init(&iter, table);
	while (g_hash_table_iter_next(&iter, &key, &value))
		g_variant_builder_add(&builder, "(^ay^ay)", key, value);
	return g_variant_builder_end(&builder);
}

void
bacon_state_to_table(GVariant *state, GHashTable *table)
{
	GVariantIter iter;
	gchar *key;
	gchar *value;

	g_hash_table_remove_all(table);
	g_variant_iter_init(&iter, state);
	while (g_variant_iter_next(&iter, "(^ay^ay)", &key, &value))
		g_hash_table_replace(table, key, value);
}

GVariant *
bacon_state_from_names(GHashTable *table)
{
	GVariantBuilder builder;
	GHashTableIter iter;
	gpointer key;

	g_variant_builder_init(&builder, G_VARIANT_TYPE("aay"));
	g_hash_table_iter_init(&iter, table);
	while (g_hash_table_iter_next(&iter, &key, NULL))
		g_variant_builder_add(&builder, "^ay", key);
	return g_variant_builder_end(&builder);
}

void
bacon_state_to_names(GVariant *state, GHashTable *table)
{
	GVariantIter iter;
	gchar *key;

	g_hash_table_remove_all(table);
	g_variant_iter_init(&iter, state);
	while (g_variant_iter_next(&iter, "^ay", &key))
		g_hash_table_replace(table, key, GINT_TO_POINTER(1));
}

/* ---- Handing over ---- */

static GVariant *
save_stage(BaconPipelineStage *stage, gboolean with_redirections)
{
	GPtrArray *argv = bacon_pipeline_stage_get_argv(stage);
	GPtrArray *redirections = bacon_pipeline_stage_get_redirections(stage);
	GVariantBuilder words;
	GVariantBuilder redirs;
	guint i;

	g_variant_builder_init(&words, G_VARIANT_TYPE("aay"));
	for (i = 0; i < argv->len; i++)
		g_variant_builder_add(&words, "^ay", g_ptr_array_index(argv, i));
	g_variant_builder_init(&redirs, G_VARIANT_TYPE("a(iiayb)"));
	for (i = 0; with_redirections && i < redirections->len; i++) {
		BaconRedirection *redir = g_ptr_array_index(redirections, i);

		g_variant_builder_add(&redirs, "(ii^ayb)", (gint)redir->mode,
		                      redir->source_fd, redir->target, redir->clobber);
	}
	return g_variant_new("(bbaaya(iiayb))", bacon_pipeline_stage_is_source(stage),
	                     bacon_pipeline_stage_get_executable(stage) != NULL,
	                     &words, &redirs);
}

gboolean
bacon_subshell_prepare(BaconChild *child, BaconShell *shell, BaconSubshellKind kind,
                       GPtrArray *stages, BaconFlags flags)
{
	g_autofree gchar *program = NULL;
	g_autoptr(GVariant) state = NULL;
	GVariant *variables;
	GVariant *own;
	GVariantBuilder builder;
	const gchar *data;
	gsize left;
	guint i;
	int fd;

	own = bacon_shell_save_state(shell);
	if (own == NULL)
		return FALSE;
	g_variant_ref_sink(own);
	program = bacon_shell_get_program();
	if (program == NULL) {
		g_variant_unref(own);
		return FALSE;
	}

	g_variant_builder_init(&builder, G_VARIANT_TYPE("a" STAGE_TYPE));
	for (i = 0; i < stages->len; i++)
		g_variant_builder_add_value(&builder, save_stage(g_ptr_array_index(stages, i),
		                                                 kind == BACON_SUBSHELL_PIPELINE));
	variables = bacon_environment_save_state(bacon_shell_get_environment(shell));
	state = g_variant_ref_sink(g_variant_new(STATE_TYPE,
		BACON_SUBSHELL_PROTOCOL, (guint)flags, kind == BACON_SUBSHELL_PIPELINE,
		&builder, own, variables));
	g_variant_unref(own);

	/* In memory, for it has the values of variables, and nowhere by name. */
	fd = memfd_create("bacon-subshell", MFD_CLOEXEC);
	if (fd < 0)
		return FALSE;
	data = g_variant_get_data(state);
	left = g_variant_get_size(state);
	while (left > 0) {
		gssize written = write(fd, data, left);

		if (written < 0 && errno == EINTR)
			continue;
		if (written <= 0) {
			close(fd);
			return FALSE;
		}
		data += written;
		left -= (gsize)written;
	}
	bacon_child_set_subshell(child, program, fd);
	return TRUE;
}

/* ---- Taking over ---- */

static BaconPipelineStage *
restore_stage(BaconShell *shell, GVariant *saved)
{
	g_autoptr(GVariantIter) words = NULL;
	g_autoptr(GVariantIter) redirs = NULL;
	g_autoptr(GPtrArray) argv = g_ptr_array_new_with_free_func(g_free);
	BaconPipelineStage *stage;
	gboolean source;
	gboolean found;
	gboolean clobber;
	gchar *text;
	gint mode;
	gint fd;

	g_variant_get(saved, "(bbaaya(iiayb))", &source, &found, &words, &redirs);
	while (g_variant_iter_next(words, "^ay", &text))
		g_ptr_array_add(argv, text);
	stage = source ? bacon_pipeline_stage_new_source(g_ptr_array_index(argv, 0)) :
	                 bacon_pipeline_stage_new(argv);
	while (g_variant_iter_next(redirs, "(ii^ayb)", &mode, &fd, &text, &clobber)) {
		BaconRedirection *redir = bacon_redirection_new((BaconRedirectionMode)mode,
		                                                fd, text, clobber);

		bacon_pipeline_stage_add_redirection(stage, redir);
		bacon_redirection_free(redir);
		g_free(text);
	}
	if (found) {
		BaconExecutable *executable =
			bacon_shell_lookup_command(shell, g_ptr_array_index(argv, 0));

		bacon_pipeline_stage_set_executable(stage, executable);
		g_clear_object(&executable);
	}
	return stage;
}

gint
bacon_subshell_main(const gchar *descriptor)
{
	g_autoptr(GMappedFile) file = NULL;
	g_autoptr(GBytes) bytes = NULL;
	g_autoptr(GVariant) state = NULL;
	g_autoptr(GVariant) stages = NULL;
	g_autoptr(GVariant) own = NULL;
	g_autoptr(GVariant) variables = NULL;
	g_autoptr(BaconPipeline) pipeline = NULL;
	g_autoptr(GError) error = NULL;
	BaconShell *shell;
	const gchar *protocol;
	gboolean whole;
	guint64 fd;
	guint flags;
	gsize i;
	gint status;
	struct sigaction interrupt;

	if (!g_ascii_string_to_unsigned(descriptor, 10, 0, G_MAXINT, &fd, NULL)) {
		g_printerr("bacon: --subshell: %s: not a descriptor\n", descriptor);
		return BACON_EXIT_CANNOT_EXEC;
	}
	file = g_mapped_file_new_from_fd((gint)fd, FALSE, &error);
	close((int)fd);
	if (file == NULL) {
		g_printerr("bacon: --subshell: %s\n", error->message);
		return BACON_EXIT_CANNOT_EXEC;
	}
	bytes = g_mapped_file_get_bytes(file);
	state = g_variant_ref_sink(g_variant_new_from_bytes(G_VARIANT_TYPE(STATE_TYPE),
	                                                    bytes, FALSE));
	g_variant_get_child(state, 0, "&s", &protocol);
	/* The program may have been replaced since it was asked. */
	if (!g_str_equal(protocol, BACON_SUBSHELL_PROTOCOL)) {
		g_printerr("bacon: --subshell: not a state this version can take\n");
		return BACON_EXIT_CANNOT_EXEC;
	}
	g_variant_get_child(state, 1, "u", &flags);
	g_variant_get_child(state, 2, "b", &whole);
	stages = g_variant_get_child_value(state, 3);
	g_variant_get_child(state, 4, "v", &own);
	g_variant_get_child(state, 5, "v", &variables);

	/* Ignored is what a background job of a script finds them. */
	if (sigaction(SIGINT, NULL, &interrupt) == 0 && interrupt.sa_handler == SIG_IGN)
		bacon_child_ignore_interrupts();

	/* A copy of a shell at a prompt is not stopped apart from it. */
	if ((flags & (BACON_FLAG_INTERACTIVE | BACON_FLAG_MONITOR)) != 0)
		signal(SIGTSTP, SIG_IGN);
	flags &= ~(guint)(BACON_FLAG_INTERACTIVE | BACON_FLAG_MONITOR);
	shell = bacon_shell_new((BaconFlags)flags);
	bacon_shell_register_default_builtins(shell);
	bacon_environment_restore_state(bacon_shell_get_environment(shell), variables);
	bacon_shell_restore_state(shell, own);
	bacon_shell_enter_child(shell);

	pipeline = bacon_pipeline_new();
	for (i = 0; i < g_variant_n_children(stages); i++) {
		g_autoptr(GVariant) saved = g_variant_get_child_value(stages, i);
		g_autoptr(BaconPipelineStage) stage = restore_stage(shell, saved);

		bacon_pipeline_add_stage(pipeline, stage);
	}
	if (whole)
		status = bacon_pipeline_execute(pipeline, shell, &error);
	else
		status = bacon_pipeline_stage_run_in_child(
			g_ptr_array_index(bacon_pipeline_get_stages(pipeline), 0), shell);
	if (error != NULL)
		g_printerr("bacon: %s\n", error->message);
	fflush(stdout);
	fflush(stderr);
	/* As a fork ends: the history, the traps and the hooks are the shell's. */
	_exit(status);
}

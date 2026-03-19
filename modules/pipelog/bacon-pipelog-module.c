/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-pipelog-module.c - Pipeline logging and analytics
 *
 * This module implements BaconPipelineObserver to log every pipeline
 * execution to ~/.local/share/bacon/pipelog.jsonl, and
 * BaconCommandInterceptor to handle the `pipelog stats` command.
 *
 * Each log entry contains: timestamp, command, exit_code,
 * duration_ms, and cwd.  Uses json-glib to build JSON objects.
 */

#define BACON_COMPILATION
#include "bacon-pipelog-module.h"
#include <interfaces/bacon-pipeline-observer.h>
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <json-glib/json-glib.h>
#include <string.h>
#include <stdio.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconPipelogModule
{
	BaconModule  parent_instance;

	gchar       *log_path;     /* path to pipelog.jsonl */
	gint64       start_time;   /* monotonic start time (us) */
	gchar       *current_cmd;  /* command string of current pipeline */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_pipelog_module_pipeline_observer_init(BaconPipelineObserverInterface *iface);
static void bacon_pipelog_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_pipelog_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconPipelogModule, bacon_pipelog_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PIPELINE_OBSERVER,
                          bacon_pipelog_module_pipeline_observer_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          bacon_pipelog_module_command_interceptor_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_pipelog_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

static gchar *
get_log_path(void)
{
	gchar *dir;
	gchar *path;

	dir = g_build_filename(g_get_user_data_dir(), "bacon", NULL);
	g_mkdir_with_parents(dir, 0755);

	path = g_build_filename(dir, "pipelog.jsonl", NULL);
	g_free(dir);
	return path;
}

/*
 * extract_command_string:
 *
 * Builds a human-readable command string from the pipeline's stages.
 */
static gchar *
extract_command_string(BaconPipeline *pl)
{
	GPtrArray *stages;
	GString *cmd;
	guint i;

	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return g_strdup("");

	cmd = g_string_new(NULL);

	for (i = 0; i < stages->len; i++)
	{
		BaconPipelineStage *stage;
		GPtrArray *argv;
		guint j;

		if (i > 0)
			g_string_append(cmd, " | ");

		stage = g_ptr_array_index(stages, i);
		argv = bacon_pipeline_stage_get_argv(stage);
		if (argv == NULL)
			continue;

		for (j = 0; j < argv->len; j++)
		{
			const gchar *arg = g_ptr_array_index(argv, j);
			if (arg == NULL)
				continue;
			if (j > 0)
				g_string_append_c(cmd, ' ');
			g_string_append(cmd, arg);
		}
	}

	return g_string_free(cmd, FALSE);
}

/*
 * append_log_entry:
 *
 * Writes a JSON line to the log file.
 */
static void
append_log_entry(const gchar *log_path,
                 const gchar *command,
                 gint         exit_code_val,
                 gint64       duration_ms,
                 const gchar *cwd)
{
	JsonBuilder *builder;
	JsonGenerator *gen;
	JsonNode *root;
	gchar *json_str;
	GDateTime *now;
	gchar *timestamp;
	FILE *fp;

	now = g_date_time_new_now_local();
	timestamp = g_date_time_format_iso8601(now);
	g_date_time_unref(now);

	builder = json_builder_new();

	json_builder_begin_object(builder);
	json_builder_set_member_name(builder, "timestamp");
	json_builder_add_string_value(builder, timestamp);
	json_builder_set_member_name(builder, "command");
	json_builder_add_string_value(builder, command);
	json_builder_set_member_name(builder, "exit_code");
	json_builder_add_int_value(builder, exit_code_val);
	json_builder_set_member_name(builder, "duration_ms");
	json_builder_add_int_value(builder, duration_ms);
	json_builder_set_member_name(builder, "cwd");
	json_builder_add_string_value(builder, cwd);
	json_builder_end_object(builder);

	root = json_builder_get_root(builder);
	gen = json_generator_new();
	json_generator_set_root(gen, root);
	json_str = json_generator_to_data(gen, NULL);

	fp = fopen(log_path, "a");
	if (fp != NULL)
	{
		fprintf(fp, "%s\n", json_str);
		fclose(fp);
	}

	g_free(json_str);
	json_node_unref(root);
	g_object_unref(gen);
	g_object_unref(builder);
	g_free(timestamp);
}

/*
 * print_stats:
 *
 * Reads the log file and prints aggregate statistics.
 */
static void
print_stats(const gchar *log_path)
{
	gchar *contents;
	gchar **lines;
	gchar **line_iter;
	GHashTable *cmd_counts;
	gint total = 0;
	gint failures = 0;
	gint64 total_duration = 0;
	GHashTableIter iter;
	gpointer key, value;
	const gchar *top_cmd = NULL;
	gint top_count = 0;

	if (!g_file_get_contents(log_path, &contents, NULL, NULL))
	{
		g_print("No pipeline log data yet.\n");
		return;
	}

	cmd_counts = g_hash_table_new_full(g_str_hash, g_str_equal,
	                                   g_free, NULL);

	lines = g_strsplit(contents, "\n", -1);
	g_free(contents);

	for (line_iter = lines; *line_iter != NULL; line_iter++)
	{
		JsonParser *parser;
		JsonNode *root;
		JsonObject *obj;
		const gchar *cmd;
		gint exit_val;
		gint64 dur;
		gint count;

		if ((*line_iter)[0] == '\0')
			continue;

		parser = json_parser_new();
		if (!json_parser_load_from_data(parser, *line_iter, -1, NULL))
		{
			g_object_unref(parser);
			continue;
		}

		root = json_parser_get_root(parser);
		if (root == NULL || !JSON_NODE_HOLDS_OBJECT(root))
		{
			g_object_unref(parser);
			continue;
		}

		obj = json_node_get_object(root);
		cmd = json_object_get_string_member(obj, "command");
		exit_val = (gint)json_object_get_int_member(obj, "exit_code");
		dur = json_object_get_int_member(obj, "duration_ms");

		total++;
		total_duration += dur;
		if (exit_val != 0)
			failures++;

		/* track command frequency */
		if (cmd != NULL)
		{
			gchar *first_word;
			const gchar *space;

			space = strchr(cmd, ' ');
			if (space != NULL)
				first_word = g_strndup(cmd, (gsize)(space - cmd));
			else
				first_word = g_strdup(cmd);

			count = GPOINTER_TO_INT(
			    g_hash_table_lookup(cmd_counts, first_word));
			count++;
			g_hash_table_insert(cmd_counts,
			                    first_word,
			                    GINT_TO_POINTER(count));
		}

		g_object_unref(parser);
	}

	g_strfreev(lines);

	/* find top command */
	g_hash_table_iter_init(&iter, cmd_counts);
	while (g_hash_table_iter_next(&iter, &key, &value))
	{
		gint count = GPOINTER_TO_INT(value);
		if (count > top_count)
		{
			top_count = count;
			top_cmd = (const gchar *)key;
		}
	}

	g_print("Pipeline Log Statistics\n");
	g_print("=======================\n");
	g_print("Total commands:    %d\n", total);
	g_print("Failures:          %d (%.1f%%)\n",
	        failures,
	        total > 0 ? (100.0 * failures / total) : 0.0);
	g_print("Avg duration:      %" G_GINT64_FORMAT "ms\n",
	        total > 0 ? total_duration / total : (gint64)0);

	if (top_cmd != NULL)
		g_print("Most used command: %s (%d times)\n", top_cmd, top_count);

	g_hash_table_destroy(cmd_counts);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_pipelog_module_activate(BaconModule *module)
{
	BaconPipelogModule *self = BACON_PIPELOG_MODULE(module);

	self->log_path = get_log_path();
	self->start_time = 0;
	self->current_cmd = NULL;
	return TRUE;
}

static void
bacon_pipelog_module_deactivate(BaconModule *module)
{
	BaconPipelogModule *self = BACON_PIPELOG_MODULE(module);

	g_clear_pointer(&self->log_path, g_free);
	g_clear_pointer(&self->current_cmd, g_free);
}

static const gchar *
bacon_pipelog_module_get_name(BaconModule *module)
{
	(void)module;
	return "pipelog";
}

static const gchar *
bacon_pipelog_module_get_description(BaconModule *module)
{
	(void)module;
	return "Logs pipeline executions to JSONL and provides analytics";
}

/* ── BaconPipelineObserver ─────────────────────────────────────────── */

static void
bacon_pipelog_module_on_stage_started(BaconPipelineObserver *self,
                                     gpointer              pipeline,
                                     guint                 stage_index)
{
	BaconPipelogModule *mod = BACON_PIPELOG_MODULE(self);

	/* capture start time and command string on first stage */
	if (stage_index == 0)
	{
		mod->start_time = g_get_monotonic_time();
		g_free(mod->current_cmd);
		mod->current_cmd = extract_command_string(BACON_PIPELINE(pipeline));
	}
}

static void
bacon_pipelog_module_on_stage_completed(BaconPipelineObserver *self,
                                       gpointer              pipeline,
                                       guint                 stage_index,
                                       gint                  exit_code)
{
	BaconPipelogModule *mod = BACON_PIPELOG_MODULE(self);
	GPtrArray *stages;
	gint64 duration_ms;
	gchar *cwd;

	(void)pipeline;

	/* only log after the final stage completes */
	stages = bacon_pipeline_get_stages(BACON_PIPELINE(pipeline));
	if (stages == NULL || stage_index != stages->len - 1)
		return;

	if (mod->start_time == 0 || mod->log_path == NULL)
		return;

	duration_ms = (g_get_monotonic_time() - mod->start_time) / 1000;
	cwd = g_get_current_dir();

	/* don't log our own "pipelog stats" command */
	if (mod->current_cmd != NULL &&
	    g_str_has_prefix(mod->current_cmd, "pipelog"))
	{
		g_free(cwd);
		return;
	}

	append_log_entry(mod->log_path,
	                 mod->current_cmd != NULL ? mod->current_cmd : "",
	                 exit_code,
	                 duration_ms,
	                 cwd);

	g_free(cwd);
	mod->start_time = 0;
}

static void
bacon_pipelog_module_pipeline_observer_init(BaconPipelineObserverInterface *iface)
{
	iface->on_stage_started   = bacon_pipelog_module_on_stage_started;
	iface->on_stage_completed = bacon_pipelog_module_on_stage_completed;
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_pipelog_module_intercept_command(BaconCommandInterceptor *self,
                                      gpointer                pipeline,
                                      gint                   *exit_code)
{
	BaconPipelogModule *mod = BACON_PIPELOG_MODULE(self);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "pipelog") != 0)
		return FALSE;

	/* check for --help / -h anywhere in the argument list */
	{
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (arg == NULL)
				continue;
			if (strcmp(arg, "--help") == 0 ||
			    strcmp(arg, "-h") == 0)
			{
				g_print("pipelog - pipeline execution logging "
				        "and analytics\n"
				        "\n"
				        "Usage:\n"
				        "  pipelog stats           Show aggregate "
				        "pipeline statistics\n"
				        "  pipelog --help          Show this help\n"
				        "\n"
				        "Examples:\n"
				        "  pipelog stats\n"
				        "\n"
				        "Statistics include:\n"
				        "  - Total commands executed\n"
				        "  - Failure rate (percentage)\n"
				        "  - Average command duration\n"
				        "  - Most frequently used command\n"
				        "\n"
				        "Logs are stored in "
				        "~/.local/share/bacon/pipelog.jsonl\n"
				        "Each entry contains: timestamp, command, "
				        "exit_code, duration_ms, cwd\n");
				*exit_code = 0;
				return TRUE;
			}
		}
	}

	/* pipelog stats */
	if (argv->len >= 2)
	{
		const gchar *subcmd = g_ptr_array_index(argv, 1);

		if (strcmp(subcmd, "stats") == 0)
		{
			if (mod->log_path != NULL)
				print_stats(mod->log_path);
			else
				g_print("Pipeline logging not active.\n");

			*exit_code = 0;
			return TRUE;
		}
	}

	g_printerr("Usage: pipelog stats\n");
	*exit_code = 1;
	return TRUE;
}

static void
bacon_pipelog_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_pipelog_module_intercept_command;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

static GPtrArray *
bacon_pipelog_module_complete(BaconCompletionProvider *provider,
                              const gchar            *line,
                              guint                   cursor_pos)
{
	GPtrArray *completions;
	gchar *trimmed;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	trimmed = g_strstrip(g_strdup(line));

	/* complete subcommands after "pipelog " */
	if (g_str_has_prefix(trimmed, "pipelog "))
	{
		completions = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(completions, g_strdup("stats"));
		g_free(trimmed);
		return completions;
	}

	/* complete the command name itself: "pipel" -> "pipelog", etc. */
	if (trimmed[0] != '\0' && g_str_has_prefix("pipelog", trimmed))
	{
		completions = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(completions, g_strdup("pipelog"));
		g_free(trimmed);
		return completions;
	}

	g_free(trimmed);
	return NULL;
}

static void
bacon_pipelog_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_pipelog_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_pipelog_module_finalize(GObject *object)
{
	BaconPipelogModule *self = BACON_PIPELOG_MODULE(object);

	g_free(self->log_path);
	g_free(self->current_cmd);

	G_OBJECT_CLASS(bacon_pipelog_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_pipelog_module_class_init(BaconPipelogModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_pipelog_module_finalize;

	module_class->activate        = bacon_pipelog_module_activate;
	module_class->deactivate      = bacon_pipelog_module_deactivate;
	module_class->get_name        = bacon_pipelog_module_get_name;
	module_class->get_description = bacon_pipelog_module_get_description;
}

static void
bacon_pipelog_module_init(BaconPipelogModule *self)
{
	self->log_path    = NULL;
	self->start_time  = 0;
	self->current_cmd = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_PIPELOG_MODULE;
}

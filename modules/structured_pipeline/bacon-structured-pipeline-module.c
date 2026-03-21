/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-structured-pipeline-module.c - Typed GVariant pipeline builtins
 *
 * This module extends BaconModule and implements:
 *   - BaconCommandInterceptor:  intercepts where, select, sort-by,
 *                                from-json, to-json, to-table, and
 *                                ls --structured
 *   - BaconCompletionProvider:  tab-completes command names, operators,
 *                                and flags
 *
 * Structured data flows through the pipeline as BaconStructuredData
 * (GVariant aa{sv}).  Commands that consume structured input read JSON
 * from stdin, apply their operation, and write JSON (or table) to
 * stdout.
 */

#define BACON_COMPILATION
#include "bacon-structured-pipeline-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <boxed/bacon-structured-data.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconStructuredPipelineModule
{
	BaconModule  parent_instance;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_structured_pipeline_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_structured_pipeline_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconStructuredPipelineModule, bacon_structured_pipeline_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
	                      bacon_structured_pipeline_module_command_interceptor_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_structured_pipeline_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * read_stdin_to_string:
 *
 * Reads all available data from stdin into a string.
 * Returns NULL if stdin is a tty or empty.
 */
static gchar *
read_stdin_to_string(void)
{
	GString *buf;
	gchar chunk[4096];
	gssize n;

	if (isatty(STDIN_FILENO))
		return NULL;

	buf = g_string_new(NULL);

	while ((n = read(STDIN_FILENO, chunk, sizeof(chunk))) > 0)
		g_string_append_len(buf, chunk, n);

	if (buf->len == 0)
	{
		g_string_free(buf, TRUE);
		return NULL;
	}

	return g_string_free(buf, FALSE);
}

/*
 * read_stdin_as_structured_data:
 *
 * Reads stdin and parses it as JSON into BaconStructuredData.
 * On failure, prints an error to stderr and returns NULL.
 */
static BaconStructuredData *
read_stdin_as_structured_data(void)
{
	gchar *input;
	BaconStructuredData *sd;
	GError *error = NULL;

	input = read_stdin_to_string();
	if (input == NULL)
	{
		g_printerr("error: no input on stdin "
		           "(pipe structured data to this command)\n");
		return NULL;
	}

	sd = bacon_structured_data_from_json(input, &error);
	g_free(input);

	if (sd == NULL)
	{
		g_printerr("error: failed to parse structured data: %s\n",
		           error ? error->message : "unknown error");
		g_clear_error(&error);
		return NULL;
	}

	return sd;
}

/*
 * has_help_flag:
 *
 * Checks whether --help or -h appears anywhere in the argv array.
 */
static gboolean
has_help_flag(GPtrArray *argv)
{
	guint i;

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg == NULL)
			continue;
		if (strcmp(arg, "--help") == 0 ||
		    strcmp(arg, "-h") == 0)
			return TRUE;
	}

	return FALSE;
}

/* ── command handlers ──────────────────────────────────────────────── */

/*
 * handle_where:
 *
 * where COLUMN OP VALUE — filter rows by predicate.
 * Operators: ==, !=, >, <, >=, <=, =~ (regex)
 */
static gboolean
handle_where(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	BaconStructuredData *result;
	gchar *output;
	const gchar *column;
	const gchar *op;
	const gchar *value;

	if (has_help_flag(argv))
	{
		g_print("where - filter structured data rows\n"
		        "\n"
		        "Usage:\n"
		        "  ... | where COLUMN OP VALUE\n"
		        "\n"
		        "Operators:\n"
		        "  ==    equal\n"
		        "  !=    not equal\n"
		        "  >     greater than\n"
		        "  <     less than\n"
		        "  >=    greater than or equal\n"
		        "  <=    less than or equal\n"
		        "  =~    regex match\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | where size > 1024\n"
		        "  from-json < data.json | where name =~ \"^test\"\n");
		*exit_code = 0;
		return TRUE;
	}

	if (argv->len < 4)
	{
		g_printerr("where: expected COLUMN OP VALUE\n"
		           "Usage: ... | where COLUMN OP VALUE\n"
		           "Try 'where --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	column = g_ptr_array_index(argv, 1);
	op     = g_ptr_array_index(argv, 2);
	value  = g_ptr_array_index(argv, 3);

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		*exit_code = 1;
		return TRUE;
	}

	result = bacon_structured_data_filter(sd, column, op, value);
	bacon_structured_data_free(sd);

	output = bacon_structured_data_to_json(result, FALSE);
	bacon_structured_data_free(result);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * handle_select:
 *
 * select COLUMN [COLUMN...] — project columns.
 */
static gboolean
handle_select(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	BaconStructuredData *result;
	gchar *output;
	GPtrArray *col_list;
	const gchar **columns;
	guint i;

	if (has_help_flag(argv))
	{
		g_print("select - project columns from structured data\n"
		        "\n"
		        "Usage:\n"
		        "  ... | select COLUMN [COLUMN...]\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | select name size\n"
		        "  from-json < data.json | select id name email\n");
		*exit_code = 0;
		return TRUE;
	}

	if (argv->len < 2)
	{
		g_printerr("select: expected at least one column name\n"
		           "Usage: ... | select COLUMN [COLUMN...]\n"
		           "Try 'select --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		*exit_code = 1;
		return TRUE;
	}

	/* build NULL-terminated column array */
	col_list = g_ptr_array_new();
	for (i = 1; i < argv->len; i++)
		g_ptr_array_add(col_list, g_ptr_array_index(argv, i));
	g_ptr_array_add(col_list, NULL);

	columns = (const gchar **)col_list->pdata;

	result = bacon_structured_data_select(sd, columns);
	g_ptr_array_free(col_list, TRUE);
	bacon_structured_data_free(sd);

	output = bacon_structured_data_to_json(result, FALSE);
	bacon_structured_data_free(result);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * handle_sort_by:
 *
 * sort-by COLUMN [--desc] — sort rows by column.
 */
static gboolean
handle_sort_by(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	BaconStructuredData *result;
	gchar *output;
	const gchar *column = NULL;
	gboolean descending = FALSE;
	guint i;

	if (has_help_flag(argv))
	{
		g_print("sort-by - sort structured data rows\n"
		        "\n"
		        "Usage:\n"
		        "  ... | sort-by COLUMN [--desc]\n"
		        "\n"
		        "Options:\n"
		        "  --desc    Sort in descending order\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | sort-by size\n"
		        "  ls --structured | sort-by size --desc\n"
		        "  from-json < data.json | sort-by name\n");
		*exit_code = 0;
		return TRUE;
	}

	/* parse args: first non-flag is column, --desc is flag */
	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg == NULL)
			continue;

		if (strcmp(arg, "--desc") == 0)
			descending = TRUE;
		else if (column == NULL)
			column = arg;
	}

	if (column == NULL)
	{
		g_printerr("sort-by: expected a column name\n"
		           "Usage: ... | sort-by COLUMN [--desc]\n"
		           "Try 'sort-by --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		*exit_code = 1;
		return TRUE;
	}

	result = bacon_structured_data_sort(sd, column, descending);
	bacon_structured_data_free(sd);

	output = bacon_structured_data_to_json(result, FALSE);
	bacon_structured_data_free(result);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * handle_from_json:
 *
 * from-json — parse JSON from stdin into structured data.
 */
static gboolean
handle_from_json(GPtrArray *argv, gint *exit_code)
{
	gchar *input;
	BaconStructuredData *sd;
	GError *error = NULL;
	gchar *output;

	if (has_help_flag(argv))
	{
		g_print("from-json - parse JSON into structured data\n"
		        "\n"
		        "Usage:\n"
		        "  from-json < file.json\n"
		        "  curl ... | from-json\n"
		        "\n"
		        "Input must be a JSON array of objects, e.g.:\n"
		        "  [{\"name\": \"foo\", \"size\": 42}, ...]\n"
		        "\n"
		        "Output is structured data (JSON) that can be\n"
		        "piped to where, select, sort-by, to-table, etc.\n");
		*exit_code = 0;
		return TRUE;
	}

	input = read_stdin_to_string();
	if (input == NULL)
	{
		g_printerr("from-json: no input on stdin\n"
		           "Usage: from-json < file.json\n");
		*exit_code = 1;
		return TRUE;
	}

	sd = bacon_structured_data_from_json(input, &error);
	g_free(input);

	if (sd == NULL)
	{
		g_printerr("from-json: %s\n",
		           error ? error->message : "failed to parse JSON");
		g_clear_error(&error);
		*exit_code = 1;
		return TRUE;
	}

	output = bacon_structured_data_to_json(sd, FALSE);
	bacon_structured_data_free(sd);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * handle_to_json:
 *
 * to-json [--pretty] — serialize structured data to JSON.
 */
static gboolean
handle_to_json(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	gchar *output;
	gboolean pretty = FALSE;
	guint i;

	if (has_help_flag(argv))
	{
		g_print("to-json - serialize structured data as JSON\n"
		        "\n"
		        "Usage:\n"
		        "  ... | to-json [--pretty]\n"
		        "\n"
		        "Options:\n"
		        "  --pretty    Pretty-print with indentation\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | to-json\n"
		        "  ls --structured | to-json --pretty\n"
		        "  ls --structured | where size > 1024 | to-json\n");
		*exit_code = 0;
		return TRUE;
	}

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg != NULL && strcmp(arg, "--pretty") == 0)
			pretty = TRUE;
	}

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		*exit_code = 1;
		return TRUE;
	}

	output = bacon_structured_data_to_json(sd, pretty);
	bacon_structured_data_free(sd);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * handle_to_table:
 *
 * to-table [--no-header] — render structured data as ASCII table.
 */
static gboolean
handle_to_table(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	gchar *output;
	gboolean show_header = TRUE;
	guint i;

	if (has_help_flag(argv))
	{
		g_print("to-table - render structured data as ASCII table\n"
		        "\n"
		        "Usage:\n"
		        "  ... | to-table [--no-header]\n"
		        "\n"
		        "Options:\n"
		        "  --no-header    Omit the header row\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | to-table\n"
		        "  from-json < data.json | to-table\n"
		        "  ls --structured | where size > 1024 | to-table\n");
		*exit_code = 0;
		return TRUE;
	}

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg != NULL && strcmp(arg, "--no-header") == 0)
			show_header = FALSE;
	}

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		*exit_code = 1;
		return TRUE;
	}

	output = bacon_structured_data_to_table(sd, show_header);
	bacon_structured_data_free(sd);

	g_print("%s", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * produce_ls_structured:
 *
 * Run ls and return structured data.  Returns NULL on error
 * (prints diagnostics to stderr and sets *exit_code).
 */
static BaconStructuredData *
produce_ls_structured(GPtrArray *argv, gint *exit_code)
{
	GPtrArray *ls_argv;
	gchar **child_argv;
	gchar *child_out = NULL;
	gchar *child_err = NULL;
	gint child_status;
	GError *error = NULL;
	gchar **lines;
	gchar **line_iter;
	GVariantBuilder rows_builder;
	GVariant *rows;
	guint i;
	gboolean has_long_flag = FALSE;

	/* build the real ls command, stripping --structured */
	ls_argv = g_ptr_array_new();
	g_ptr_array_add(ls_argv, (gpointer)"/usr/bin/ls");

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg == NULL)
			continue;
		if (strcmp(arg, "--structured") == 0)
			continue;
		if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0)
		{
			g_print("ls --structured - produce structured directory listing\n"
			        "\n"
			        "Usage:\n"
			        "  ls --structured [PATH...]\n"
			        "\n"
			        "Runs ls and outputs structured data with columns:\n"
			        "  permissions, links, owner, group, size, date, name\n"
			        "\n"
			        "Pipe to where, select, sort-by, to-table, or to-json:\n"
			        "  ls --structured | where size > 1024 | to-table\n"
			        "  ls --structured | sort-by size --desc | select name size\n"
			        "  ls --structured | to-json --pretty\n");
			g_ptr_array_free(ls_argv, TRUE);
			*exit_code = 0;
			return NULL;
		}
		g_ptr_array_add(ls_argv, (gpointer)arg);

		/* check if user already passed -l */
		if (arg[0] == '-' && strchr(arg, 'l') != NULL)
			has_long_flag = TRUE;
	}

	/* ensure long format with consistent time style */
	if (!has_long_flag)
		g_ptr_array_add(ls_argv, (gpointer)"-la");
	g_ptr_array_add(ls_argv, (gpointer)"--time-style=long-iso");
	g_ptr_array_add(ls_argv, NULL);

	child_argv = (gchar **)ls_argv->pdata;

	if (!g_spawn_sync(NULL, child_argv, NULL,
	                  G_SPAWN_SEARCH_PATH,
	                  NULL, NULL,
	                  &child_out, &child_err,
	                  &child_status, &error))
	{
		g_printerr("ls --structured: failed to run ls: %s\n",
		           error ? error->message : "unknown error");
		g_clear_error(&error);
		g_ptr_array_free(ls_argv, TRUE);
		g_free(child_out);
		g_free(child_err);
		*exit_code = 1;
		return NULL;
	}

	g_ptr_array_free(ls_argv, TRUE);
	g_free(child_err);

	if (!g_spawn_check_wait_status(child_status, NULL))
	{
		g_printerr("ls --structured: ls exited with error\n");
		g_free(child_out);
		*exit_code = 1;
		return NULL;
	}

	/*
	 * Parse ls -la --time-style=long-iso output.
	 * Format: permissions links owner group size date time name
	 * Example: -rw-r--r-- 1 zach zach 4096 2026-03-15 10:30 file.txt
	 * Skip "total N" line and empty lines.
	 */
	g_variant_builder_init(&rows_builder, G_VARIANT_TYPE("aa{sv}"));

	lines = g_strsplit(child_out, "\n", -1);
	g_free(child_out);

	for (line_iter = lines; *line_iter != NULL; line_iter++)
	{
		gchar *line = *line_iter;
		gchar **fields;
		const gchar *perms;
		const gchar *links_str;
		const gchar *owner;
		const gchar *group;
		const gchar *size_str;
		const gchar *date_str;
		const gchar *time_str;
		GString *name_buf;
		gchar *date_combined;
		gint64 size_val;
		guint nfields;
		guint j;

		g_strstrip(line);
		if (line[0] == '\0')
			continue;

		/* skip "total N" line */
		if (g_str_has_prefix(line, "total "))
			continue;

		/*
		 * Split into at most 8 fields so that filenames with
		 * spaces are preserved in the last field.
		 */
		fields = g_strsplit_set(line, " \t", -1);

		/* count non-empty fields */
		nfields = 0;
		for (j = 0; fields[j] != NULL; j++)
		{
			if (fields[j][0] != '\0')
				nfields++;
		}

		/*
		 * We need at least 8 non-empty fields:
		 * perms, links, owner, group, size, date, time, name
		 */
		if (nfields < 8)
		{
			g_strfreev(fields);
			continue;
		}

		/*
		 * Walk fields, skipping empty strings from
		 * consecutive whitespace.
		 */
		{
			GPtrArray *nonempty;
			guint fi;

			nonempty = g_ptr_array_new();
			for (fi = 0; fields[fi] != NULL; fi++)
			{
				if (fields[fi][0] != '\0')
					g_ptr_array_add(nonempty, fields[fi]);
			}

			perms     = g_ptr_array_index(nonempty, 0);
			links_str = g_ptr_array_index(nonempty, 1);
			owner     = g_ptr_array_index(nonempty, 2);
			group     = g_ptr_array_index(nonempty, 3);
			size_str  = g_ptr_array_index(nonempty, 4);
			date_str  = g_ptr_array_index(nonempty, 5);
			time_str  = g_ptr_array_index(nonempty, 6);

			/* name is everything from field 7 onward */
			name_buf = g_string_new(NULL);
			for (fi = 7; fi < nonempty->len; fi++)
			{
				if (fi > 7)
					g_string_append_c(name_buf, ' ');
				g_string_append(name_buf,
				                (const gchar *)g_ptr_array_index(nonempty, fi));
			}

			date_combined = g_strdup_printf("%s %s", date_str, time_str);
			size_val = g_ascii_strtoll(size_str, NULL, 10);

			g_variant_builder_open(&rows_builder, G_VARIANT_TYPE("a{sv}"));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "permissions",
			                      g_variant_new_string(perms));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "links",
			                      g_variant_new_int64(g_ascii_strtoll(links_str, NULL, 10)));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "owner",
			                      g_variant_new_string(owner));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "group",
			                      g_variant_new_string(group));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "size",
			                      g_variant_new_int64(size_val));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "date",
			                      g_variant_new_string(date_combined));
			g_variant_builder_add(&rows_builder, "{sv}",
			                      "name",
			                      g_variant_new_string(name_buf->str));
			g_variant_builder_close(&rows_builder);

			g_free(date_combined);
			g_string_free(name_buf, TRUE);
			g_ptr_array_free(nonempty, TRUE);
		}

		g_strfreev(fields);
	}

	g_strfreev(lines);

	rows = g_variant_builder_end(&rows_builder);
	*exit_code = 0;
	return bacon_structured_data_new(rows);
}

/*
 * handle_ls_structured:
 *
 * ls --structured — run ls and produce structured output.
 * Removes --structured from args, runs /usr/bin/ls -la --time-style=long-iso,
 * parses the output into columns: permissions, links, owner, group, size,
 * date, name.
 */
static gboolean
handle_ls_structured(GPtrArray *argv, gint *exit_code)
{
	BaconStructuredData *sd;
	gchar *output;

	sd = produce_ls_structured(argv, exit_code);
	if (sd == NULL)
		return TRUE;

	output = bacon_structured_data_to_json(sd, FALSE);
	bacon_structured_data_free(sd);

	g_print("%s\n", output);
	g_free(output);

	*exit_code = 0;
	return TRUE;
}

/*
 * apply_stage_to_data:
 *
 * Apply a structured pipeline stage (where, select, sort-by, to-json,
 * to-table) to existing BaconStructuredData.  Returns a new
 * BaconStructuredData (caller owns) for chaining stages, or NULL if
 * this was a terminal stage (to-json, to-table) that already printed
 * output.  Sets *exit_code on error.  Sets *handled to FALSE if the
 * command is not a known structured stage.
 */
static BaconStructuredData *
apply_stage_to_data(BaconStructuredData *sd,
                    GPtrArray           *argv,
                    gint                *exit_code,
                    gboolean            *handled,
                    gboolean            *terminal)
{
	const gchar *cmd;
	BaconStructuredData *result;

	*handled = TRUE;
	*terminal = FALSE;

	if (argv == NULL || argv->len == 0)
	{
		*handled = FALSE;
		return NULL;
	}

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL)
	{
		*handled = FALSE;
		return NULL;
	}

	/* where COLUMN OP VALUE — filter rows */
	if (strcmp(cmd, "where") == 0)
	{
		const gchar *column;
		const gchar *op;
		const gchar *value;

		if (argv->len < 4)
		{
			g_printerr("where: expected COLUMN OP VALUE\n");
			*exit_code = 1;
			return NULL;
		}

		column = g_ptr_array_index(argv, 1);
		op     = g_ptr_array_index(argv, 2);
		value  = g_ptr_array_index(argv, 3);

		result = bacon_structured_data_filter(sd, column, op, value);
		*exit_code = 0;
		return result;
	}

	/* select COLUMN [COLUMN...] — project columns */
	if (strcmp(cmd, "select") == 0)
	{
		GPtrArray *col_list;
		const gchar **columns;
		guint i;

		if (argv->len < 2)
		{
			g_printerr("select: expected at least one column name\n");
			*exit_code = 1;
			return NULL;
		}

		col_list = g_ptr_array_new();
		for (i = 1; i < argv->len; i++)
			g_ptr_array_add(col_list, g_ptr_array_index(argv, i));
		g_ptr_array_add(col_list, NULL);

		columns = (const gchar **)col_list->pdata;
		result = bacon_structured_data_select(sd, columns);
		g_ptr_array_free(col_list, TRUE);

		*exit_code = 0;
		return result;
	}

	/* sort-by COLUMN [--desc] — sort rows */
	if (strcmp(cmd, "sort-by") == 0)
	{
		const gchar *column = NULL;
		gboolean descending = FALSE;
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (arg == NULL)
				continue;
			if (strcmp(arg, "--desc") == 0)
				descending = TRUE;
			else if (column == NULL)
				column = arg;
		}

		if (column == NULL)
		{
			g_printerr("sort-by: expected a column name\n");
			*exit_code = 1;
			return NULL;
		}

		result = bacon_structured_data_sort(sd, column, descending);
		*exit_code = 0;
		return result;
	}

	/* to-json [--pretty] — terminal: print JSON */
	if (strcmp(cmd, "to-json") == 0)
	{
		gboolean pretty = FALSE;
		gchar *output;
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (arg != NULL && strcmp(arg, "--pretty") == 0)
				pretty = TRUE;
		}

		output = bacon_structured_data_to_json(sd, pretty);
		g_print("%s\n", output);
		g_free(output);

		*exit_code = 0;
		*terminal = TRUE;
		return NULL;
	}

	/* to-table [--no-header] — terminal: print table */
	if (strcmp(cmd, "to-table") == 0)
	{
		gboolean show_header = TRUE;
		gchar *output;
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (arg != NULL && strcmp(arg, "--no-header") == 0)
				show_header = FALSE;
		}

		output = bacon_structured_data_to_table(sd, show_header);
		g_print("%s", output);
		g_free(output);

		*exit_code = 0;
		*terminal = TRUE;
		return NULL;
	}

	/* from-json — terminal: re-parse (identity in pipeline) */
	if (strcmp(cmd, "from-json") == 0)
	{
		/* in a pipeline, from-json on structured data is a no-op */
		*exit_code = 0;
		return bacon_structured_data_copy(sd);
	}

	/* unknown command — not a structured stage */
	*handled = FALSE;
	return NULL;
}

/*
 * is_structured_command:
 *
 * Returns TRUE if the stage's command is a known structured pipeline
 * command (where, select, sort-by, to-json, to-table, from-json).
 */
static gboolean
is_structured_command(GPtrArray *argv)
{
	const gchar *cmd;

	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL)
		return FALSE;

	return (strcmp(cmd, "where") == 0 ||
	        strcmp(cmd, "select") == 0 ||
	        strcmp(cmd, "sort-by") == 0 ||
	        strcmp(cmd, "to-json") == 0 ||
	        strcmp(cmd, "to-table") == 0 ||
	        strcmp(cmd, "from-json") == 0);
}

/*
 * is_ls_structured:
 *
 * Returns TRUE if argv represents an "ls --structured" invocation.
 */
static gboolean
is_ls_structured(GPtrArray *argv)
{
	const gchar *cmd;
	guint i;

	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "ls") != 0)
		return FALSE;

	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);
		if (arg != NULL && strcmp(arg, "--structured") == 0)
			return TRUE;
	}

	return FALSE;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_structured_pipeline_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_structured_pipeline_module_deactivate(BaconModule *module)
{
	(void)module;
}

static const gchar *
bacon_structured_pipeline_module_get_name(BaconModule *module)
{
	(void)module;
	return "structured_pipeline";
}

static const gchar *
bacon_structured_pipeline_module_get_description(BaconModule *module)
{
	(void)module;
	return "Typed GVariant pipeline builtins (where, select, sort-by, from-json, to-json, to-table)";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_structured_pipeline_module_intercept_command(BaconCommandInterceptor *self,
                                                   gpointer                pipeline,
                                                   gint                   *exit_code)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;

	(void)self;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL)
		return FALSE;

	/*
	 * Multi-stage structured pipeline:
	 *   ls --structured | where ... | sort-by ... | to-table
	 *
	 * If the first stage is a structured producer and ALL
	 * subsequent stages are known structured commands, process
	 * the entire pipeline in-memory.
	 */
	if (stages->len > 1 && is_ls_structured(argv))
	{
		guint i;
		gboolean all_structured = TRUE;

		/* verify all downstream stages are structured commands */
		for (i = 1; i < stages->len; i++)
		{
			BaconPipelineStage *st;
			GPtrArray *st_argv;

			st = g_ptr_array_index(stages, i);
			st_argv = bacon_pipeline_stage_get_argv(st);

			if (!is_structured_command(st_argv))
			{
				all_structured = FALSE;
				break;
			}
		}

		if (all_structured)
		{
			BaconStructuredData *sd;

			sd = produce_ls_structured(argv, exit_code);
			if (sd == NULL)
				return TRUE;

			/* chain through each subsequent stage */
			for (i = 1; i < stages->len; i++)
			{
				BaconPipelineStage *st;
				GPtrArray *st_argv;
				BaconStructuredData *next;
				gboolean handled;
				gboolean terminal;

				st = g_ptr_array_index(stages, i);
				st_argv = bacon_pipeline_stage_get_argv(st);

				next = apply_stage_to_data(sd, st_argv,
				                           exit_code,
				                           &handled,
				                           &terminal);
				bacon_structured_data_free(sd);

				if (terminal)
					return TRUE;

				if (!handled || next == NULL)
				{
					*exit_code = 1;
					return TRUE;
				}

				sd = next;
			}

			/*
			 * If we reach here, the last stage was not
			 * terminal — output JSON by default.
			 */
			{
				gchar *output;

				output = bacon_structured_data_to_json(sd, FALSE);
				bacon_structured_data_free(sd);
				g_print("%s\n", output);
				g_free(output);
			}

			*exit_code = 0;
			return TRUE;
		}
	}

	/* single-stage commands */

	/* ls --structured: check if argv[0] is "ls" and any arg is "--structured" */
	if (strcmp(cmd, "ls") == 0)
	{
		guint i;

		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (arg != NULL && strcmp(arg, "--structured") == 0)
				return handle_ls_structured(argv, exit_code);
		}

		return FALSE;
	}

	if (strcmp(cmd, "where") == 0)
		return handle_where(argv, exit_code);

	if (strcmp(cmd, "select") == 0)
		return handle_select(argv, exit_code);

	if (strcmp(cmd, "sort-by") == 0)
		return handle_sort_by(argv, exit_code);

	if (strcmp(cmd, "from-json") == 0)
		return handle_from_json(argv, exit_code);

	if (strcmp(cmd, "to-json") == 0)
		return handle_to_json(argv, exit_code);

	if (strcmp(cmd, "to-table") == 0)
		return handle_to_table(argv, exit_code);

	return FALSE;
}

static void
bacon_structured_pipeline_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_structured_pipeline_module_intercept_command;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

/*
 * Known command names provided by this module.
 */
static const gchar *structured_commands[] = {
	"where", "select", "sort-by",
	"from-json", "to-json", "to-table",
	NULL
};

/*
 * Operators for the where command.
 */
static const gchar *where_operators[] = {
	"==", "!=", ">", "<", ">=", "<=", "=~",
	NULL
};

static GPtrArray *
bacon_structured_pipeline_module_complete(BaconCompletionProvider *provider,
                                          const gchar            *line,
                                          guint                   cursor_pos)
{
	GPtrArray *results;
	gchar *trimmed;
	guint i;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	trimmed = g_strstrip(g_strdup(line));

	/*
	 * After "where COLUMN ", complete operators.
	 * Detect this as: starts with "where ", has two tokens so far,
	 * and we're typing the third.
	 */
	if (g_str_has_prefix(trimmed, "where "))
	{
		gchar **tokens;
		guint n_tokens;

		tokens = g_strsplit(trimmed, " ", -1);

		/* count non-empty tokens */
		n_tokens = 0;
		for (i = 0; tokens[i] != NULL; i++)
		{
			if (tokens[i][0] != '\0')
				n_tokens++;
		}

		/*
		 * "where COLUMN " -> 2 tokens + trailing space means
		 * we're completing the operator (third token).
		 * "where COLUMN =" -> 3 tokens, partial operator.
		 */
		if (n_tokens == 2 ||
		    (n_tokens == 3 && !g_str_has_suffix(trimmed, " ")))
		{
			const gchar *prefix = "";
			gsize prefix_len = 0;

			if (n_tokens == 3)
			{
				/* find the last non-empty token as prefix */
				guint j;

				for (j = i; j > 0; j--)
				{
					if (tokens[j - 1][0] != '\0')
					{
						prefix = tokens[j - 1];
						prefix_len = strlen(prefix);
						break;
					}
				}
			}

			results = g_ptr_array_new_with_free_func(g_free);
			for (i = 0; where_operators[i] != NULL; i++)
			{
				if (prefix_len == 0 ||
				    g_str_has_prefix(where_operators[i], prefix))
					g_ptr_array_add(results,
					                g_strdup(where_operators[i]));
			}

			g_strfreev(tokens);
			g_free(trimmed);

			if (results->len == 0)
			{
				g_ptr_array_unref(results);
				return NULL;
			}
			return results;
		}

		g_strfreev(tokens);
	}

	/*
	 * After "sort-by " or "sort-by COLUMN ", complete --desc.
	 */
	if (g_str_has_prefix(trimmed, "sort-by "))
	{
		gchar **tokens;
		guint n_tokens;

		tokens = g_strsplit(trimmed, " ", -1);
		n_tokens = 0;
		for (i = 0; tokens[i] != NULL; i++)
		{
			if (tokens[i][0] != '\0')
				n_tokens++;
		}

		/* "sort-by COLUMN " -> offer --desc */
		if (n_tokens >= 2)
		{
			const gchar *last_tok = "";
			guint j;

			for (j = i; j > 0; j--)
			{
				if (tokens[j - 1][0] != '\0')
				{
					last_tok = tokens[j - 1];
					break;
				}
			}

			if (g_str_has_suffix(trimmed, " ") ||
			    g_str_has_prefix("--desc", last_tok))
			{
				/* don't offer if already present */
				gboolean already = FALSE;
				guint k;

				for (k = 0; tokens[k] != NULL; k++)
				{
					if (strcmp(tokens[k], "--desc") == 0)
					{
						already = TRUE;
						break;
					}
				}

				if (!already &&
				    (g_str_has_suffix(trimmed, " ") ||
				     g_str_has_prefix("--desc", last_tok)))
				{
					results = g_ptr_array_new_with_free_func(g_free);
					g_ptr_array_add(results, g_strdup("--desc"));
					g_strfreev(tokens);
					g_free(trimmed);
					return results;
				}
			}
		}

		g_strfreev(tokens);
	}

	/*
	 * After "to-json ", complete --pretty.
	 */
	if (g_str_has_prefix(trimmed, "to-json "))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("--pretty"));
		g_free(trimmed);
		return results;
	}

	/*
	 * After "to-table ", complete --no-header.
	 */
	if (g_str_has_prefix(trimmed, "to-table "))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("--no-header"));
		g_free(trimmed);
		return results;
	}

	/*
	 * Complete command names themselves.
	 * Match partial input like "whe" -> "where", "sel" -> "select", etc.
	 */
	if (trimmed[0] != '\0' && strchr(trimmed, ' ') == NULL)
	{
		results = g_ptr_array_new_with_free_func(g_free);

		for (i = 0; structured_commands[i] != NULL; i++)
		{
			if (g_str_has_prefix(structured_commands[i], trimmed))
				g_ptr_array_add(results,
				                g_strdup(structured_commands[i]));
		}

		g_free(trimmed);

		if (results->len == 0)
		{
			g_ptr_array_unref(results);
			return NULL;
		}
		return results;
	}

	g_free(trimmed);
	return NULL;
}

static void
bacon_structured_pipeline_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_structured_pipeline_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_structured_pipeline_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_structured_pipeline_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_structured_pipeline_module_class_init(BaconStructuredPipelineModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_structured_pipeline_module_finalize;

	module_class->activate        = bacon_structured_pipeline_module_activate;
	module_class->deactivate      = bacon_structured_pipeline_module_deactivate;
	module_class->get_name        = bacon_structured_pipeline_module_get_name;
	module_class->get_description = bacon_structured_pipeline_module_get_description;
}

static void
bacon_structured_pipeline_module_init(BaconStructuredPipelineModule *self)
{
	(void)self;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_STRUCTURED_PIPELINE_MODULE;
}

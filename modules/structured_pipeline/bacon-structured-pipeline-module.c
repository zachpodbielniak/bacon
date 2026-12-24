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

#include <gio/gio.h>
#include <gmodule.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <boxed/bacon-redirection.h>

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

/* ── forward declarations for helpers defined after handlers ────────── */

static gchar *   expand_size_suffix(const gchar *value);
static gboolean  parse_where_args(GPtrArray *argv, GPtrArray *redirections,
                                  gchar **out_column, gchar **out_op,
                                  gchar **out_value);

/* ── command handlers ──────────────────────────────────────────────── */

/*
 * handle_where:
 *
 * where COLUMN OP VALUE — filter rows by predicate.
 * Operators: ==, !=, >, <, >=, <=, =~ (regex)
 */
static gboolean
handle_where(GPtrArray *argv, GPtrArray *redirections, gint *exit_code)
{
	BaconStructuredData *sd;
	BaconStructuredData *result;
	gchar *output;
	gchar *column;
	gchar *op;
	gchar *value;

	if (has_help_flag(argv))
	{
		g_print("where - filter structured data rows\n"
		        "\n"
		        "Usage:\n"
		        "  ... | where COLUMN OP VALUE\n"
		        "  ... | where { .COLUMN OP VALUE }\n"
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
		        "Size suffixes: K, M, G, T (e.g. 1M = 1048576)\n"
		        "\n"
		        "Examples:\n"
		        "  ls --structured | where size > 1024\n"
		        "  ls --structured | where { .size > 1M }\n"
		        "  from-json < data.json | where name =~ \"^test\"\n");
		*exit_code = 0;
		return TRUE;
	}

	if (!parse_where_args(argv, redirections, &column, &op, &value))
	{
		g_printerr("where: expected COLUMN OP VALUE\n"
		           "Usage: ... | where COLUMN OP VALUE\n"
		           "       ... | where { .COLUMN OP VALUE }\n"
		           "Try 'where --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	sd = read_stdin_as_structured_data();
	if (sd == NULL)
	{
		g_free(column);
		g_free(op);
		g_free(value);
		*exit_code = 1;
		return TRUE;
	}

	result = bacon_structured_data_filter(sd, column, op, value);
	bacon_structured_data_free(sd);

	g_free(column);
	g_free(op);
	g_free(value);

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
 * handle_builtins:
 *
 * builtins — list all structured pipeline builtin commands,
 * their descriptions, and I/O types.
 */
static gboolean
handle_builtins(GPtrArray *argv, gint *exit_code)
{
	(void)argv;

	g_print(
	    "Structured Pipeline Builtins\n"
	    "\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "  %-20s %-44s %s\n"
	    "\n"
	    "Output types:\n"
	    "  GVariant    Structured data (aa{sv}), pipeable to other builtins\n"
	    "  text        Plain text output\n",
	    "COMMAND", "DESCRIPTION", "OUTPUT",
	    "ls --structured",    "Enumerate directory as structured data",     "GVariant",
	    "where",              "Filter rows by column predicate",            "GVariant",
	    "select",             "Project (pick) columns",                     "GVariant",
	    "sort-by",            "Sort rows by column [--desc]",              "GVariant",
	    "from-json",          "Parse JSON from stdin into structured data", "GVariant",
	    "to-json",            "Serialize structured data as JSON text",     "text",
	    "to-table",           "Render structured data as ASCII table",      "text",
	    "builtins",           "List structured pipeline builtins",          "text");

	*exit_code = 0;
	return TRUE;
}

/*
 * mode_to_string:
 *
 * Converts a POSIX file mode to an ls-style permission string
 * (e.g., "-rwxr-xr-x").
 */
static gchar *
mode_to_string(guint32 mode)
{
	gchar buf[11];

	switch (mode & S_IFMT)
	{
	case S_IFDIR:  buf[0] = 'd'; break;
	case S_IFLNK:  buf[0] = 'l'; break;
	case S_IFCHR:  buf[0] = 'c'; break;
	case S_IFBLK:  buf[0] = 'b'; break;
	case S_IFIFO:  buf[0] = 'p'; break;
	case S_IFSOCK: buf[0] = 's'; break;
	default:       buf[0] = '-'; break;
	}

	buf[1] = (mode & S_IRUSR) ? 'r' : '-';
	buf[2] = (mode & S_IWUSR) ? 'w' : '-';
	buf[3] = (mode & S_ISUID)
	             ? ((mode & S_IXUSR) ? 's' : 'S')
	             : ((mode & S_IXUSR) ? 'x' : '-');
	buf[4] = (mode & S_IRGRP) ? 'r' : '-';
	buf[5] = (mode & S_IWGRP) ? 'w' : '-';
	buf[6] = (mode & S_ISGID)
	             ? ((mode & S_IXGRP) ? 's' : 'S')
	             : ((mode & S_IXGRP) ? 'x' : '-');
	buf[7] = (mode & S_IROTH) ? 'r' : '-';
	buf[8] = (mode & S_IWOTH) ? 'w' : '-';
	buf[9] = (mode & S_ISVTX)
	             ? ((mode & S_IXOTH) ? 't' : 'T')
	             : ((mode & S_IXOTH) ? 'x' : '-');
	buf[10] = '\0';

	return g_strdup(buf);
}

/*
 * expand_size_suffix:
 *
 * Expands human-readable size suffixes to byte values.
 * Supports K (1024), M (1048576), G (1073741824), T (1099511627776).
 * Returns a newly allocated string with the expanded value,
 * or a copy of the original if no suffix is found.
 */
static gchar *
expand_size_suffix(const gchar *value)
{
	gsize len;
	gchar suffix;
	gchar *num_part;
	gchar *end;
	gdouble num;
	gint64 multiplier;

	if (value == NULL)
		return NULL;

	len = strlen(value);
	if (len < 2)
		return g_strdup(value);

	suffix = value[len - 1];

	switch (suffix)
	{
	case 'K': case 'k': multiplier = 1024;            break;
	case 'M': case 'm': multiplier = 1048576;         break;
	case 'G': case 'g': multiplier = 1073741824;      break;
	case 'T': case 't': multiplier = 1099511627776LL; break;
	default:
		return g_strdup(value);
	}

	num_part = g_strndup(value, len - 1);
	num = g_ascii_strtod(num_part, &end);

	if (end == num_part || *end != '\0')
	{
		g_free(num_part);
		return g_strdup(value);
	}

	g_free(num_part);
	return g_strdup_printf("%" G_GINT64_FORMAT, (gint64)(num * multiplier));
}

/*
 * parse_where_args:
 *
 * Extracts column, operator, and value from a 'where' command,
 * supporting both flat syntax (where col op val) and brace syntax
 * (where { .col op val }).
 *
 * In brace syntax, the shell parser consumes > and < as redirections,
 * so operators must be reconstructed from the BaconRedirection array.
 *
 * Parser behavior for brace syntax:
 *   where { .size > 1M }  -> argv["{",".size","}"]  redir OUTPUT->"1M"
 *   where { .size >= 1M } -> argv["{",".size","1M","}"] redir OUTPUT->"="
 *   where { .size < 1M }  -> argv["{",".size","}"]  redir INPUT->"1M"
 *   where { .size <= 1M } -> argv["{",".size","1M","}"] redir INPUT->"="
 *   where { .name == x }  -> argv["{",".name","==","x","}"] no redir
 *   where { .name != x }  -> argv["{",".name","!=","x","}"] no redir
 *
 * Returns TRUE on success, FALSE if args are invalid.
 * All output strings are owned by the caller and must be freed.
 */
static gboolean
parse_where_args(GPtrArray  *argv,
                 GPtrArray  *redirections,
                 gchar     **out_column,
                 gchar     **out_op,
                 gchar     **out_value)
{
	const gchar *col_raw;

	*out_column = NULL;
	*out_op = NULL;
	*out_value = NULL;

	if (argv == NULL || argv->len < 4)
		return FALSE;

	/* check for brace syntax: where { ... } */
	if (strcmp((const gchar *)g_ptr_array_index(argv, 1), "{") == 0)
	{
		/* extract column, strip leading '.' */
		col_raw = g_ptr_array_index(argv, 2);
		if (col_raw[0] == '.')
			*out_column = g_strdup(col_raw + 1);
		else
			*out_column = g_strdup(col_raw);

		/* check redirections for > and < operators */
		if (redirections != NULL && redirections->len > 0)
		{
			guint i;

			for (i = 0; i < redirections->len; i++)
			{
				BaconRedirection *redir;
				BaconRedirectionMode mode;
				const gchar *target;

				redir = g_ptr_array_index(redirections, i);
				mode = bacon_redirection_get_mode(redir);
				target = bacon_redirection_get_target(redir);

				if (mode == BACON_REDIR_OUTPUT)
				{
					if (strcmp(target, "=") == 0)
					{
						/* >= : "=" is redir target, value is argv[3] */
						*out_op = g_strdup(">=");
						if (argv->len >= 5)
							*out_value = expand_size_suffix(
							    g_ptr_array_index(argv, 3));
					}
					else
					{
						/* > : value is the redir target */
						*out_op = g_strdup(">");
						*out_value = expand_size_suffix(target);
					}
					return (*out_value != NULL);
				}
				else if (mode == BACON_REDIR_INPUT)
				{
					if (strcmp(target, "=") == 0)
					{
						/* <= : "=" is redir target, value is argv[3] */
						*out_op = g_strdup("<=");
						if (argv->len >= 5)
							*out_value = expand_size_suffix(
							    g_ptr_array_index(argv, 3));
					}
					else
					{
						/* < : value is the redir target */
						*out_op = g_strdup("<");
						*out_value = expand_size_suffix(target);
					}
					return (*out_value != NULL);
				}
			}
		}

		/* no redirections — op and value in argv: where { .col op val } */
		if (argv->len >= 6)
		{
			*out_op = g_strdup(g_ptr_array_index(argv, 3));
			*out_value = expand_size_suffix(g_ptr_array_index(argv, 4));
			return TRUE;
		}

		/* not enough args for brace syntax */
		g_free(*out_column);
		*out_column = NULL;
		return FALSE;
	}

	/* flat syntax: where col op val */
	*out_column = g_strdup(g_ptr_array_index(argv, 1));
	*out_op = g_strdup(g_ptr_array_index(argv, 2));
	*out_value = expand_size_suffix(g_ptr_array_index(argv, 3));
	return TRUE;
}

/*
 * produce_ls_structured:
 *
 * Enumerate directory contents using GIO and return structured data.
 * Returns NULL on error (prints diagnostics to stderr and sets
 * *exit_code).
 */
static BaconStructuredData *
produce_ls_structured(GPtrArray *argv, gint *exit_code)
{
	const gchar *dir_path = NULL;
	gboolean show_hidden = TRUE;  /* default: show all (like ls -a) */
	GFile *dir_file;
	GFileEnumerator *enumer;
	GFileInfo *info;
	GError *error = NULL;
	GVariantBuilder rows_builder;
	GVariant *rows;
	guint i;
	gchar *cwd;

	/* parse arguments: skip --structured, find path args */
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
			        "Enumerates directory and outputs structured data with columns:\n"
			        "  permissions, links, owner, group, size, date, name, type\n"
			        "\n"
			        "Pipe to where, select, sort-by, to-table, or to-json:\n"
			        "  ls --structured | where size > 1024 | to-table\n"
			        "  ls --structured | sort-by size --desc | select name size\n"
			        "  ls --structured | to-json --pretty\n");
			*exit_code = 0;
			return NULL;
		}
		/* skip flags we don't need — accept but ignore */
		if (arg[0] == '-')
			continue;
		/* first non-flag arg is the directory path */
		if (dir_path == NULL)
			dir_path = arg;
	}

	/* default to CWD */
	if (dir_path == NULL)
	{
		cwd = g_get_current_dir();
		dir_file = g_file_new_for_path(cwd);
		g_free(cwd);
	}
	else
	{
		dir_file = g_file_new_for_path(dir_path);
	}

	enumer = g_file_enumerate_children(
	             dir_file,
	             G_FILE_ATTRIBUTE_STANDARD_NAME ","
	             G_FILE_ATTRIBUTE_STANDARD_TYPE ","
	             G_FILE_ATTRIBUTE_STANDARD_SIZE ","
	             G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN ","
	             G_FILE_ATTRIBUTE_STANDARD_IS_SYMLINK ","
	             G_FILE_ATTRIBUTE_STANDARD_SYMLINK_TARGET ","
	             G_FILE_ATTRIBUTE_UNIX_MODE ","
	             G_FILE_ATTRIBUTE_UNIX_NLINK ","
	             G_FILE_ATTRIBUTE_OWNER_USER ","
	             G_FILE_ATTRIBUTE_OWNER_GROUP ","
	             G_FILE_ATTRIBUTE_TIME_MODIFIED,
	             G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
	             NULL, &error);

	if (enumer == NULL)
	{
		g_printerr("ls --structured: cannot open '%s': %s\n",
		           dir_path ? dir_path : ".",
		           error ? error->message : "unknown error");
		g_clear_error(&error);
		g_object_unref(dir_file);
		*exit_code = 1;
		return NULL;
	}

	g_variant_builder_init(&rows_builder, G_VARIANT_TYPE("aa{sv}"));

	while ((info = g_file_enumerator_next_file(enumer, NULL, NULL)) != NULL)
	{
		const gchar *name;
		guint32 mode;
		gint64 size;
		guint32 nlink;
		const gchar *owner;
		const gchar *group;
		guint64 mtime;
		GDateTime *dt;
		gchar *date_str;
		gchar *perms_str;
		const gchar *ftype;

		name = g_file_info_get_name(info);

		/* skip hidden unless -a (default: show all) */
		if (!show_hidden &&
		    g_file_info_get_is_hidden(info))
		{
			g_object_unref(info);
			continue;
		}

		mode = g_file_info_get_attribute_uint32(info,
		           G_FILE_ATTRIBUTE_UNIX_MODE);
		size = (gint64)g_file_info_get_size(info);
		nlink = g_file_info_get_attribute_uint32(info,
		            G_FILE_ATTRIBUTE_UNIX_NLINK);
		owner = g_file_info_get_attribute_string(info,
		            G_FILE_ATTRIBUTE_OWNER_USER);
		group = g_file_info_get_attribute_string(info,
		            G_FILE_ATTRIBUTE_OWNER_GROUP);
		mtime = g_file_info_get_attribute_uint64(info,
		            G_FILE_ATTRIBUTE_TIME_MODIFIED);

		dt = g_date_time_new_from_unix_local((gint64)mtime);
		date_str = dt ? g_date_time_format(dt, "%Y-%m-%d %H:%M")
		             : g_strdup("unknown");
		if (dt != NULL)
			g_date_time_unref(dt);

		perms_str = mode_to_string(mode);

		switch (g_file_info_get_file_type(info))
		{
		case G_FILE_TYPE_DIRECTORY:     ftype = "directory"; break;
		case G_FILE_TYPE_SYMBOLIC_LINK: ftype = "symlink";   break;
		case G_FILE_TYPE_SPECIAL:       ftype = "special";   break;
		default:                        ftype = "file";      break;
		}

		g_variant_builder_open(&rows_builder, G_VARIANT_TYPE("a{sv}"));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "permissions",
		                      g_variant_new_string(perms_str));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "links",
		                      g_variant_new_int64((gint64)nlink));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "owner",
		                      g_variant_new_string(owner ? owner : "?"));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "group",
		                      g_variant_new_string(group ? group : "?"));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "size",
		                      g_variant_new_int64(size));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "date",
		                      g_variant_new_string(date_str));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "name",
		                      g_variant_new_string(name ? name : "?"));
		g_variant_builder_add(&rows_builder, "{sv}",
		                      "type",
		                      g_variant_new_string(ftype));
		g_variant_builder_close(&rows_builder);

		g_free(date_str);
		g_free(perms_str);
		g_object_unref(info);
	}

	g_object_unref(enumer);
	g_object_unref(dir_file);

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
                    GPtrArray           *redirections,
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
		gchar *column;
		gchar *op;
		gchar *value;

		if (!parse_where_args(argv, redirections, &column, &op, &value))
		{
			g_printerr("where: expected COLUMN OP VALUE\n");
			*exit_code = 1;
			return NULL;
		}

		result = bacon_structured_data_filter(sd, column, op, value);
		g_free(column);
		g_free(op);
		g_free(value);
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

	/* sort-by / sort COLUMN [--desc] — sort rows */
	if (strcmp(cmd, "sort-by") == 0 || strcmp(cmd, "sort") == 0)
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

static gboolean run_structured_chain(GPtrArray *stages, guint start,
                                     gint *exit_code);
static gboolean run_one_structured_stage(BaconPipelineStage *stage,
                                         gint *exit_code);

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

/*
 * is_structured_stage:
 *
 * Returns TRUE if stage @index of a pipeline is one of ours.
 *
 * `sort` is another name of sort-by where rows come in, and nowhere else: it
 * is a program too, and `cmd | sort` was claimed for a command that no
 * handler here ran, so it printed nothing.
 */
static gboolean
is_structured_stage(GPtrArray *stages, guint index)
{
	GPtrArray *argv = bacon_pipeline_stage_get_argv(g_ptr_array_index(stages, index));
	GPtrArray *before;
	const gchar *cmd;
	guint i;

	if (is_structured_command(argv))
		return TRUE;
	if (index == 0 || argv == NULL || argv->len == 0 ||
	    g_strcmp0(g_ptr_array_index(argv, 0), "sort") != 0)
		return FALSE;

	/* any other option is one of the program's */
	for (i = 1; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);

		if (arg != NULL && arg[0] == '-' && strcmp(arg, "--desc") != 0)
			return FALSE;
	}

	/* what to-json and to-table give is text */
	before = bacon_pipeline_stage_get_argv(g_ptr_array_index(stages, index - 1));
	if (is_ls_structured(before))
		return TRUE;
	if (!is_structured_stage(stages, index - 1))
		return FALSE;
	cmd = g_ptr_array_index(before, 0);
	return strcmp(cmd, "to-json") != 0 && strcmp(cmd, "to-table") != 0;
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
	 *   ls --structured | to-json --pretty | grep permi
	 *
	 * If the first stage is a structured producer, find the longest
	 * prefix of structured commands and process them in-memory.
	 * Any remaining non-structured stages get the text output
	 * piped through them via popen.
	 */
	/*
	 * A structured verb in a *later* stage: `echo JSON | from-json |
	 * where ...`.
	 *
	 * The chaining below only triggers when stage 0 is a producer this
	 * module recognises (ls --structured), so a pipeline whose first
	 * stage is an ordinary command was declined outright and the verbs
	 * were reported as "command not found".  Run the non-structured
	 * prefix, feed its output in as stdin, and let the verbs chain from
	 * there.
	 */
	if (stages->len > 1 && !is_structured_command(argv) &&
	    !is_ls_structured(argv))
	{
		guint k;
		gboolean rest_structured;

		/* Find the first structured verb. */
		for (k = 1; k < stages->len; k++)
		{
			if (is_structured_stage(stages, k))
				break;
		}

		/* Every stage from there on must be one of ours; if some
		 * external command is mixed in, this is not our pipeline. */
		rest_structured = (k < stages->len);
		if (rest_structured)
		{
			guint j;

			for (j = k; j < stages->len; j++)
			{
				if (!is_structured_stage(stages, j))
				{
					rest_structured = FALSE;
					break;
				}
			}
		}

		if (rest_structured)
		{
			GString *prefix;
			guint j;
			FILE *fp;
			GString *captured;
			gchar buf[4096];
			size_t n;
			int pipefd[2];
			int saved_stdin;
			gboolean ok;

			/* Build the prefix as a shell command line. */
			prefix = g_string_new(NULL);
			for (j = 0; j < k; j++)
			{
				BaconPipelineStage *st;
				GPtrArray *st_argv;
				guint a;

				if (j > 0)
					g_string_append(prefix, " | ");

				st = g_ptr_array_index(stages, j);
				st_argv = bacon_pipeline_stage_get_argv(st);

				for (a = 0; a < st_argv->len; a++)
				{
					gchar *quoted;

					if (a > 0)
						g_string_append_c(prefix, ' ');
					quoted = g_shell_quote(
					    g_ptr_array_index(st_argv, a));
					g_string_append(prefix, quoted);
					g_free(quoted);
				}
			}

			captured = g_string_new(NULL);
			fp = popen(prefix->str, "r");
			g_string_free(prefix, TRUE);

			if (fp == NULL)
			{
				g_string_free(captured, TRUE);
				*exit_code = 1;
				return TRUE;
			}

			while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
				g_string_append_len(captured, buf, (gssize)n);
			pclose(fp);

			/* Hand the captured text to the chain as stdin. */
			if (pipe(pipefd) < 0)
			{
				g_string_free(captured, TRUE);
				*exit_code = 1;
				return TRUE;
			}

			{
				const gchar *w = captured->str;
				gsize remaining = captured->len;

				/* A large payload would block on a pipe
				 * nobody is draining yet, so write through a
				 * child. */
				if (fork() == 0)
				{
					close(pipefd[0]);
					while (remaining > 0)
					{
						gssize wrote;

						wrote = write(pipefd[1], w,
						              remaining);
						if (wrote <= 0)
							break;
						w += wrote;
						remaining -= (gsize)wrote;
					}
					close(pipefd[1]);
					_exit(0);
				}
			}

			close(pipefd[1]);
			g_string_free(captured, TRUE);

			saved_stdin = dup(STDIN_FILENO);
			dup2(pipefd[0], STDIN_FILENO);
			close(pipefd[0]);

			ok = run_structured_chain(stages, k, exit_code);

			dup2(saved_stdin, STDIN_FILENO);
			close(saved_stdin);
			wait(NULL);

			if (!ok)
				*exit_code = 1;
			return TRUE;
		}
	}

	if (stages->len > 1 && is_ls_structured(argv))
	{
		guint i;
		guint structured_end;  /* index past last structured stage */
		BaconStructuredData *sd;
		gchar *text_output = NULL;

		/* find the end of the structured prefix */
		structured_end = 1;
		for (i = 1; i < stages->len; i++)
		{
			if (!is_structured_stage(stages, i))
				break;

			structured_end = i + 1;
		}

		/* process the structured prefix in-memory */
		sd = produce_ls_structured(argv, exit_code);
		if (sd == NULL)
			return TRUE;

		for (i = 1; i < structured_end; i++)
		{
			BaconPipelineStage *st;
			GPtrArray *st_argv;
			const gchar *st_cmd;

			st = g_ptr_array_index(stages, i);
			st_argv = bacon_pipeline_stage_get_argv(st);
			st_cmd = g_ptr_array_index(st_argv, 0);

			/*
			 * If this is a terminal stage (to-json, to-table)
			 * and there are non-structured stages after it,
			 * capture the text output as a string instead of
			 * printing it — so we can pipe it through the
			 * remaining stages.
			 */
			if (structured_end < stages->len &&
			    (strcmp(st_cmd, "to-json") == 0 ||
			     strcmp(st_cmd, "to-table") == 0))
			{
				if (strcmp(st_cmd, "to-json") == 0)
				{
					gboolean pretty = FALSE;
					guint j;

					for (j = 1; j < st_argv->len; j++)
					{
						const gchar *a;

						a = g_ptr_array_index(st_argv, j);
						if (a != NULL &&
						    strcmp(a, "--pretty") == 0)
							pretty = TRUE;
					}

					text_output =
					    bacon_structured_data_to_json(
					        sd, pretty);
				}
				else
				{
					gboolean show_header = TRUE;
					guint j;

					for (j = 1; j < st_argv->len; j++)
					{
						const gchar *a;

						a = g_ptr_array_index(st_argv, j);
						if (a != NULL &&
						    strcmp(a, "--no-header") == 0)
							show_header = FALSE;
					}

					text_output =
					    bacon_structured_data_to_table(
					        sd, show_header);
				}

				bacon_structured_data_free(sd);
				sd = NULL;
				break;
			}
			else
			{
				BaconStructuredData *next;
				gboolean handled;
				gboolean terminal;

				next = apply_stage_to_data(
				    sd, st_argv,
				    bacon_pipeline_stage_get_redirections(st),
				    exit_code, &handled, &terminal);
				bacon_structured_data_free(sd);
				sd = NULL;

				if (terminal)
					return TRUE;

				if (!handled || next == NULL)
				{
					*exit_code = 1;
					return TRUE;
				}

				sd = next;
			}
		}

		/*
		 * If there are non-structured stages remaining, we need
		 * text output to pipe through them.
		 */
		if (structured_end < stages->len)
		{
			/*
			 * The structured prefix didn't end with a terminal
			 * stage, so sd still holds structured data.
			 * Convert to JSON by default.
			 */
			if (sd != NULL)
			{
				text_output = bacon_structured_data_to_json(sd, FALSE);
				bacon_structured_data_free(sd);
				sd = NULL;
			}

			if (text_output != NULL)
			{
				GString *cmd_str;
				FILE *fp;

				/* build shell command from remaining stages */
				cmd_str = g_string_new(NULL);

				for (i = structured_end; i < stages->len; i++)
				{
					BaconPipelineStage *st;
					GPtrArray *st_argv;
					guint j;

					if (i > structured_end)
						g_string_append(cmd_str, " | ");

					st = g_ptr_array_index(stages, i);
					st_argv = bacon_pipeline_stage_get_argv(st);

					for (j = 0; j < st_argv->len; j++)
					{
						gchar *quoted;

						if (j > 0)
							g_string_append_c(cmd_str, ' ');

						quoted = g_shell_quote(
						    g_ptr_array_index(st_argv, j));
						g_string_append(cmd_str, quoted);
						g_free(quoted);
					}
				}

				fp = popen(cmd_str->str, "w");
				g_string_free(cmd_str, TRUE);

				if (fp != NULL)
				{
					fputs(text_output, fp);
					fputc('\n', fp);
					*exit_code = WEXITSTATUS(pclose(fp));
				}
				else
				{
					g_print("%s\n", text_output);
					*exit_code = 0;
				}

				g_free(text_output);
				return TRUE;
			}
		}

		/*
		 * All stages were structured and none was terminal —
		 * output JSON by default.
		 */
		if (sd != NULL)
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
		return handle_where(argv,
		                    bacon_pipeline_stage_get_redirections(stage),
		                    exit_code);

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

	if (strcmp(cmd, "builtins") == 0)
		return handle_builtins(argv, exit_code);

	return FALSE;
}


/*
 * run_one_structured_stage:
 *
 * Runs a single structured verb for @stage.  Mirrors the single-stage
 * dispatch at the end of intercept_command(); factored out so a chain
 * can invoke each verb in turn.
 */
static gboolean
run_one_structured_stage(BaconPipelineStage *stage, gint *exit_code)
{
	GPtrArray *argv;
	const gchar *cmd;

	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL)
		return FALSE;

	if (strcmp(cmd, "where") == 0)
		return handle_where(argv,
		                    bacon_pipeline_stage_get_redirections(stage),
		                    exit_code);
	if (strcmp(cmd, "select") == 0)
		return handle_select(argv, exit_code);
	if (strcmp(cmd, "sort-by") == 0 || strcmp(cmd, "sort") == 0)
		return handle_sort_by(argv, exit_code);
	if (strcmp(cmd, "from-json") == 0)
		return handle_from_json(argv, exit_code);
	if (strcmp(cmd, "to-json") == 0)
		return handle_to_json(argv, exit_code);
	if (strcmp(cmd, "to-table") == 0)
		return handle_to_table(argv, exit_code);

	return FALSE;
}

/*
 * run_structured_chain:
 *
 * Runs stages [@start, end) as a chain of structured verbs.
 *
 * Each verb reads stdin and writes stdout, so they are chained by
 * pointing stdout at a pipe and making that pipe the next verb's stdin.
 * The last verb writes to the real stdout.  Whatever is already on stdin
 * when this is called feeds the first verb.
 */
static gboolean
run_structured_chain(GPtrArray *stages, guint start, gint *exit_code)
{
	int saved_stdin;
	int saved_stdout;
	guint i;
	gboolean ok = TRUE;

	saved_stdin = dup(STDIN_FILENO);
	saved_stdout = dup(STDOUT_FILENO);

	for (i = start; i < stages->len; i++)
	{
		BaconPipelineStage *stage;
		gboolean is_last;
		int pipefd[2];

		stage = g_ptr_array_index(stages, i);
		is_last = (i + 1 == stages->len);

		if (!is_last)
		{
			if (pipe(pipefd) < 0)
			{
				ok = FALSE;
				break;
			}
			fflush(stdout);
			dup2(pipefd[1], STDOUT_FILENO);
			close(pipefd[1]);
		}

		if (!run_one_structured_stage(stage, exit_code))
			ok = FALSE;

		fflush(stdout);

		if (!is_last)
		{
			/* Restore stdout, then make this verb's output the
			 * next one's input. */
			dup2(saved_stdout, STDOUT_FILENO);
			dup2(pipefd[0], STDIN_FILENO);
			close(pipefd[0]);
		}

		if (!ok)
			break;
	}

	fflush(stdout);
	dup2(saved_stdin, STDIN_FILENO);
	dup2(saved_stdout, STDOUT_FILENO);
	close(saved_stdin);
	close(saved_stdout);

	return ok;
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
	"builtins",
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

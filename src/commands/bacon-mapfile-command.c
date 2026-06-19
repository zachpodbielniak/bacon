/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-mapfile-command.c - mapfile/readarray builtin: read lines from a
 *                           file descriptor into an indexed array
 *
 * Usage: mapfile [-d delim] [-n count] [-O origin] [-s count] [-t]
 *                 [-u fd] [-C callback] [-c quantum] [array]
 *
 * Options (bash-compatible subset; -C/-c callback evaluation is deferred):
 *   -d delim  use DELIM to terminate each line (default newline)
 *   -n count  copy at most COUNT lines
 *   -O origin begin storing lines at array index ORIGIN (default 0)
 *   -s count  discard the first COUNT lines read
 *   -t        remove a trailing DELIM from each line
 *   -u fd     read lines from file descriptor FD (default stdin)
 *
 * With no ARRAY name, the default is MAPFILE.
 */

#define BACON_COMPILATION
#include "bacon-mapfile-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct _BaconMapfileCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconMapfileCommand, bacon_mapfile_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_mapfile_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "mapfile";
}

static const gchar *
bacon_mapfile_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "mapfile [-d delim] [-n count] [-O origin] [-s count] [-t] "
	       "[-u fd] [array]";
}

static const gchar *
bacon_mapfile_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Read lines from a file descriptor into an indexed array.";
}

/* Read all bytes available on @fd into a freshly allocated GString.
 * Returns NULL on read error (errno preserved by caller). */
static GString *
read_all_fd(gint fd)
{
	GString *buf;
	gchar chunk[4096];
	gssize n;

	buf = g_string_new(NULL);

	while ((n = read(fd, chunk, sizeof(chunk))) > 0)
		g_string_append_len(buf, chunk, (gsize)n);

	if (n < 0) {
		/* EINTR is retried by the loop; anything else is an error. */
		if (errno != EINTR) {
			g_string_free(buf, TRUE);
			return NULL;
		}
	}

	return buf;
}

/* Split @buf into lines on @delim, applying @trim and the skip/limit rules,
 * appending the resulting strings to @out.  Returns the number of lines
 * appended (after skip and limit).  A trailing delim with no following
 * content does not produce a final empty element (matches bash). */
static guint
split_into_lines(const GString *buf,
                 gchar            delim,
                 gboolean          trim,
                 gint              skip,
                 gint              limit,
                 GPtrArray        *out)
{
	gsize i;
	gsize start;
	gint seen;
	gint taken;

	seen = 0;   /* lines completed so far (before skip/limit) */
	taken = 0;  /* lines stored (after skip) */
	start = 0;

	for (i = 0; i < buf->len; i++) {
		if (buf->str[i] != delim)
			continue;

		/* A line ends at the delim: segment is [start, i].  With -t the
		 * delim is dropped from the stored element; without -t it is
		 * retained (bash keeps the trailing newline unless -t). */
		if (seen >= skip) {
			if (limit < 0 || taken < limit) {
				gsize len;
				gchar *line;

				len = trim ? (i - start) : (i - start + 1);
				line = g_strndup(buf->str + start, len);
				g_ptr_array_add(out, line);
				taken++;
			}
		}
		seen++;
		start = i + 1;
	}

	/* Trailing content with no final delim: bash still emits a final
	 * element; there is no delim to strip or retain. */
	if (start < buf->len) {
		if (seen >= skip && (limit < 0 || taken < limit)) {
			gchar *line;

			line = g_strndup(buf->str + start, buf->len - start);
			g_ptr_array_add(out, line);
			taken++;
		}
	}

	return (guint)taken;
}

static gint
bacon_mapfile_command_run(BaconCommand  *cmd,
                            gint          argc,
                            gchar       **argv,
                            gpointer      shell_ptr,
                            GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gboolean flag_trim = FALSE;
	gchar delim = '\n';
	gint limit = -1;     /* -n count, -1 = unlimited */
	gint origin = 0;     /* -O origin */
	gint skip = 0;       /* -s count */
	gint fd = STDIN_FILENO; /* -u fd */
	const gchar *array_name = "MAPFILE";
	gint i;
	GString *buf;
	GPtrArray *out;

	(void)cmd;
	(void)error;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;
	if (env == NULL) {
		g_printerr("mapfile: no shell environment\n");
		return 1;
	}

	/* Parse options */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		}

		if (g_strcmp0(argv[i], "-t") == 0) {
			flag_trim = TRUE;
			i++;
		} else if (g_strcmp0(argv[i], "-d") == 0 && i + 1 < argc) {
			delim = argv[i + 1][0];
			i += 2;
		} else if (g_strcmp0(argv[i], "-n") == 0 && i + 1 < argc) {
			limit = atoi(argv[i + 1]);
			i += 2;
		} else if (g_strcmp0(argv[i], "-O") == 0 && i + 1 < argc) {
			origin = atoi(argv[i + 1]);
			i += 2;
		} else if (g_strcmp0(argv[i], "-s") == 0 && i + 1 < argc) {
			skip = atoi(argv[i + 1]);
			i += 2;
		} else if (g_strcmp0(argv[i], "-u") == 0 && i + 1 < argc) {
			fd = atoi(argv[i + 1]);
			i += 2;
		} else {
			break;
		}
	}

	/* The first non-option operand is the array name. */
	if (i < argc)
		array_name = argv[i];

	if (origin < 0)
		origin = 0;
	if (skip < 0)
		skip = 0;

	/* Read everything from the fd. */
	buf = read_all_fd(fd);
	if (buf == NULL) {
		g_printerr("mapfile: read error\n");
		return 1;
	}

	out = g_ptr_array_new_with_free_func(g_free);
	split_into_lines(buf, delim, flag_trim, skip, limit, out);
	g_string_free(buf, TRUE);

	/* Build the final array, preserving any existing elements below
	 * @origin when appending (bash leaves indices < origin untouched). */
	{
		GPtrArray *existing;
		GPtrArray *result;
		guint j;

		existing = bacon_environment_get_array(env, array_name);
		result = g_ptr_array_new_with_free_func(g_free);

		/* Preserve existing elements up to (but not including) origin. */
		if (existing != NULL) {
			guint copy;

			copy = existing->len;
			if (origin >= 0 && (guint)origin < copy)
				copy = (guint)origin;
			for (j = 0; j < copy; j++)
				g_ptr_array_add(result,
				    g_strdup(g_ptr_array_index(existing, j)));
		}

		/* If origin is beyond the existing length, pad with empty strings
		 * so the first new element lands at the requested index. */
		while (result->len < (guint)origin)
			g_ptr_array_add(result, g_strdup(""));

		/* Append the freshly read lines. */
		for (j = 0; j < out->len; j++)
			g_ptr_array_add(result,
			    g_strdup(g_ptr_array_index(out, j)));

		bacon_environment_set_array(env, array_name, result);
		g_ptr_array_unref(result);
	}

	g_ptr_array_unref(out);
	return 0;
}

static void
bacon_mapfile_command_class_init(BaconMapfileCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_mapfile_command_run;
	cmd_class->get_name  = bacon_mapfile_command_get_name;
	cmd_class->get_usage = bacon_mapfile_command_get_usage;
	cmd_class->get_help  = bacon_mapfile_command_get_help;
}

static void
bacon_mapfile_command_init(BaconMapfileCommand *self)
{
	(void)self;
}

BaconMapfileCommand *
bacon_mapfile_command_new(void)
{
	return g_object_new(BACON_TYPE_MAPFILE_COMMAND, NULL);
}
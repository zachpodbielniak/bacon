/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-read-command.c - read builtin: read a line from stdin
 *
 * Usage: read [-r] [-p prompt] [-n nchars] [-t timeout] [name ...]
 *
 * Options:
 *   -r         do not allow backslashes to escape characters
 *   -p prompt  output PROMPT without a trailing newline before reading
 *   -n nchars  return after reading NCHARS characters
 *   -t timeout time out and return failure if input not received
 *              within TIMEOUT seconds
 *
 * If no NAMEs supplied, the line is stored in $REPLY.
 */

#define BACON_COMPILATION
#include "bacon-read-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>

struct _BaconReadCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconReadCommand, bacon_read_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_read_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "read";
}

static const gchar *
bacon_read_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "read [-r] [-p prompt] [-n nchars] [-t timeout] [name ...]";
}

static const gchar *
bacon_read_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Read a line from standard input and split into fields.";
}

static gint
bacon_read_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	BaconEnvironment *env;
	gboolean raw = FALSE;
	const gchar *prompt = NULL;
	gint nchars = -1;
	gint timeout_secs = -1;
	gint i;
	gint name_start;
	GString *line;
	gint ch;

	(void)cmd;
	(void)error;

	env = bacon_shell_get_environment(BACON_SHELL(shell));

	/* Parse options */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		if (g_strcmp0(argv[i], "-r") == 0) {
			raw = TRUE;
			i++;
		} else if (g_strcmp0(argv[i], "-p") == 0 && i + 1 < argc) {
			prompt = argv[i + 1];
			i += 2;
		} else if (g_strcmp0(argv[i], "-n") == 0 && i + 1 < argc) {
			nchars = atoi(argv[i + 1]);
			i += 2;
		} else if (g_strcmp0(argv[i], "-t") == 0 && i + 1 < argc) {
			timeout_secs = atoi(argv[i + 1]);
			i += 2;
		} else if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		} else {
			break;
		}
	}

	name_start = i;

	/* Print prompt */
	if (prompt != NULL) {
		fputs(prompt, stderr);
		fflush(stderr);
	}

	/* Handle timeout */
	if (timeout_secs >= 0) {
		struct pollfd pfd;

		pfd.fd = STDIN_FILENO;
		pfd.events = POLLIN;

		if (poll(&pfd, 1, timeout_secs * 1000) <= 0)
			return 1; /* timeout or error */
	}

	/* Read input */
	line = g_string_new(NULL);

	if (nchars > 0) {
		/* Read exactly N characters */
		gint count = 0;

		while (count < nchars && (ch = getchar()) != EOF) {
			g_string_append_c(line, (gchar)ch);
			count++;
		}
	} else {
		/* Read until newline or EOF */
		gboolean escaped = FALSE;

		while ((ch = getchar()) != EOF) {
			if (ch == '\n') {
				if (escaped && !raw) {
					escaped = FALSE;
					continue; /* line continuation */
				}
				break;
			}

			if (!raw && ch == '\\' && !escaped) {
				escaped = TRUE;
				continue;
			}

			if (escaped) {
				if (raw)
					g_string_append_c(line, '\\');
				escaped = FALSE;
			}

			g_string_append_c(line, (gchar)ch);
		}

		if (ch == EOF && line->len == 0) {
			g_string_free(line, TRUE);
			return 1;
		}
	}

	/* Assign to variables */
	if (name_start >= argc) {
		/* No variable names given — store in REPLY */
		bacon_environment_set(env, "REPLY", line->str);
	} else {
		gchar **words;
		gint nnames;
		gint wi;

		nnames = argc - name_start;

		/* Split into at most nnames words (last var gets the rest) */
		words = g_strsplit(line->str, " ", nnames);

		for (wi = 0; words[wi] != NULL && name_start + wi < argc; wi++) {
			if (wi == nnames - 1 && words[wi + 1] != NULL) {
				/* Last variable gets remaining words joined */
				gchar *rest;

				rest = g_strjoinv(" ", words + wi);
				bacon_environment_set(env, argv[name_start + wi], rest);
				g_free(rest);
				break;
			}
			bacon_environment_set(env, argv[name_start + wi], words[wi]);
		}

		/* Set remaining vars to empty */
		for (; name_start + wi < argc; wi++)
			bacon_environment_set(env, argv[name_start + wi], "");

		g_strfreev(words);
	}

	g_string_free(line, TRUE);
	return 0;
}

static void
bacon_read_command_class_init(BaconReadCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_read_command_run;
	cmd_class->get_name  = bacon_read_command_get_name;
	cmd_class->get_usage = bacon_read_command_get_usage;
	cmd_class->get_help  = bacon_read_command_get_help;
}

static void
bacon_read_command_init(BaconReadCommand *self)
{
	(void)self;
}

BaconReadCommand *
bacon_read_command_new(void)
{
	return g_object_new(BACON_TYPE_READ_COMMAND, NULL);
}

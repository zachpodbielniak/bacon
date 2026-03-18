/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-echo-command.c - echo builtin: write arguments to stdout
 *
 * Supports:
 *   -n    do not output trailing newline
 *   -e    interpret backslash escape sequences
 *   -E    disable interpretation of escape sequences (default)
 *
 * Escape sequences (with -e):
 *   \\    backslash
 *   \a    alert (bell)
 *   \b    backspace
 *   \c    suppress further output
 *   \e    escape character
 *   \f    form feed
 *   \n    newline
 *   \r    carriage return
 *   \t    horizontal tab
 *   \v    vertical tab
 *   \0nnn octal value
 *   \xHH  hex value
 */

#define BACON_COMPILATION
#include "bacon-echo-command.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <string.h>

struct _BaconEchoCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconEchoCommand, bacon_echo_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_echo_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "echo";
}

static const gchar *
bacon_echo_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "echo [-neE] [string ...]";
}

static const gchar *
bacon_echo_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Write arguments to standard output.";
}

/*
 * expand_escapes:
 *
 * Processes backslash escape sequences in @src, writing to @dest.
 * Returns %FALSE if \c was encountered (suppress further output).
 */
static gboolean
expand_escapes(const gchar *src,
               GString     *dest)
{
	const gchar *p;

	for (p = src; *p != '\0'; p++) {
		if (*p != '\\') {
			g_string_append_c(dest, *p);
			continue;
		}

		p++;
		switch (*p) {
		case '\0':
			g_string_append_c(dest, '\\');
			return TRUE;
		case '\\': g_string_append_c(dest, '\\'); break;
		case 'a':  g_string_append_c(dest, '\a'); break;
		case 'b':  g_string_append_c(dest, '\b'); break;
		case 'c':  return FALSE; /* suppress further output */
		case 'e':  g_string_append_c(dest, '\033'); break;
		case 'f':  g_string_append_c(dest, '\f'); break;
		case 'n':  g_string_append_c(dest, '\n'); break;
		case 'r':  g_string_append_c(dest, '\r'); break;
		case 't':  g_string_append_c(dest, '\t'); break;
		case 'v':  g_string_append_c(dest, '\v'); break;
		case '0': {
			/* octal: \0nnn (up to 3 digits) */
			guint val = 0;
			gint i;

			for (i = 0; i < 3 && p[1] >= '0' && p[1] <= '7'; i++) {
				p++;
				val = val * 8 + (guint)(*p - '0');
			}
			g_string_append_c(dest, (gchar)(val & 0xFF));
			break;
		}
		case 'x': {
			/* hex: \xHH (up to 2 digits) */
			guint val = 0;
			gint i;

			for (i = 0; i < 2 && g_ascii_isxdigit(p[1]); i++) {
				p++;
				val = val * 16 + (guint)g_ascii_xdigit_value(*p);
			}
			g_string_append_c(dest, (gchar)(val & 0xFF));
			break;
		}
		default:
			g_string_append_c(dest, '\\');
			g_string_append_c(dest, *p);
			break;
		}
	}

	return TRUE;
}

static gint
bacon_echo_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell,
                       GError      **error)
{
	gboolean newline = TRUE;
	gboolean escapes = FALSE;
	gint i;
	GString *output;

	(void)cmd;
	(void)shell;
	(void)error;

	/* Parse options (echo doesn't use -- to stop option parsing) */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		const gchar *p;
		gboolean valid = TRUE;

		for (p = argv[i] + 1; *p != '\0'; p++) {
			switch (*p) {
			case 'n': newline = FALSE; break;
			case 'e': escapes = TRUE; break;
			case 'E': escapes = FALSE; break;
			default: valid = FALSE; break;
			}
			if (!valid) break;
		}
		if (!valid) break;
		i++;
	}

	output = g_string_new(NULL);

	for (; i < argc; i++) {
		/* Add space between arguments */
		if (output->len > 0)
			g_string_append_c(output, ' ');

		if (escapes) {
			if (!expand_escapes(argv[i], output))
				break; /* \c encountered */
		} else {
			g_string_append(output, argv[i]);
		}
	}

	if (newline)
		g_string_append_c(output, '\n');

	fputs(output->str, stdout);
	fflush(stdout);

	g_string_free(output, TRUE);
	return 0;
}

static void
bacon_echo_command_class_init(BaconEchoCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_echo_command_run;
	cmd_class->get_name  = bacon_echo_command_get_name;
	cmd_class->get_usage = bacon_echo_command_get_usage;
	cmd_class->get_help  = bacon_echo_command_get_help;
}

static void
bacon_echo_command_init(BaconEchoCommand *self)
{
	(void)self;
}

BaconEchoCommand *
bacon_echo_command_new(void)
{
	return g_object_new(BACON_TYPE_ECHO_COMMAND, NULL);
}

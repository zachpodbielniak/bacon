/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-printf-command.c - printf builtin: formatted output
 *
 * Usage: printf FORMAT [ARGUMENT ...]
 *
 * Formats and prints ARGUMENTS under control of the FORMAT.
 * FORMAT is reused as many times as necessary to consume all ARGUMENTs.
 *
 * Supports:  %s %d %i %o %u %x %X %f %e %g %c %%
 * Escape sequences: \\ \a \b \e \f \n \r \t \v \' \" \0nnn \xHH
 */

#define BACON_COMPILATION
#include "bacon-printf-command.h"
#include "../bacon-types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct _BaconPrintfCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconPrintfCommand, bacon_printf_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_printf_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "printf";
}

static const gchar *
bacon_printf_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "printf FORMAT [ARGUMENT ...]";
}

static const gchar *
bacon_printf_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Format and print ARGUMENTS under control of FORMAT.";
}

/* Expand escape sequences in the format string, where \\0 is a byte like any */
static GString *
expand_format_escapes(const gchar *fmt)
{
	GString *out;
	const gchar *p;

	out = g_string_new(NULL);

	for (p = fmt; *p != '\0'; p++) {
		if (*p != '\\') {
			g_string_append_c(out, *p);
			continue;
		}

		p++;
		switch (*p) {
		case '\0':
			g_string_append_c(out, '\\');
			goto done;
		case '\\': g_string_append_c(out, '\\'); break;
		case 'a':  g_string_append_c(out, '\a'); break;
		case 'b':  g_string_append_c(out, '\b'); break;
		case 'e':  g_string_append_c(out, '\033'); break;
		case 'f':  g_string_append_c(out, '\f'); break;
		case 'n':  g_string_append_c(out, '\n'); break;
		case 'r':  g_string_append_c(out, '\r'); break;
		case 't':  g_string_append_c(out, '\t'); break;
		case 'v':  g_string_append_c(out, '\v'); break;
		case '\'': g_string_append_c(out, '\''); break;
		case '"':  g_string_append_c(out, '"'); break;
		case '0': case '1': case '2': case '3':
		case '4': case '5': case '6': case '7': {
			guint val = (guint)(*p - '0');
			gint i;

			/* \nnn, the first digit included */
			for (i = 1; i < 3 && p[1] >= '0' && p[1] <= '7'; i++) {
				p++;
				val = val * 8 + (guint)(*p - '0');
			}
			g_string_append_c(out, (gchar)(val & 0xFF));
			break;
		}
		case 'x': {
			guint val = 0;
			gint i;

			for (i = 0; i < 2 && g_ascii_isxdigit(p[1]); i++) {
				p++;
				val = val * 16 + (guint)g_ascii_xdigit_value(*p);
			}
			g_string_append_c(out, (gchar)(val & 0xFF));
			break;
		}
		default:
			g_string_append_c(out, '\\');
			g_string_append_c(out, *p);
			break;
		}
	}

done:
	return out;
}

/*
 * get_next_arg:
 *
 * Returns the next argument from argv, advancing *arg_idx.
 * Returns "" if no more arguments.
 */
static const gchar *
get_next_arg(gchar **argv,
             gint    argc,
             gint   *arg_idx)
{
	if (*arg_idx >= argc)
		return "";
	return argv[(*arg_idx)++];
}

/* printf builtin must use dynamic format strings by design */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"

static gint
bacon_printf_command_run(BaconCommand  *cmd,
                         gint          argc,
                         gchar       **argv,
                         gpointer      shell,
                         GError      **error)
{
	const gchar *fmt_raw;
	g_autoptr(GString) fmt = NULL;
	const gchar *p;
	gint arg_idx;
	gboolean has_args;

	(void)cmd;
	(void)shell;

	if (argc < 2) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "printf: usage: printf format [arguments]");
		return 1;
	}

	fmt_raw = argv[1];
	fmt = expand_format_escapes(fmt_raw);
	arg_idx = 2;

	/* Process format string, reusing if there are remaining args */
	do {
		gint start_arg_idx;

		start_arg_idx = arg_idx;
		has_args = FALSE;

		for (p = fmt->str; p < fmt->str + fmt->len; p++) {
			if (*p != '%') {
				putchar(*p);
				continue;
			}

			p++;
			if (*p == '\0') {
				putchar('%');
				break;
			}

			if (*p == '%') {
				putchar('%');
				continue;
			}

			/* Collect flags, width, precision */
			{
				GString *spec;
				const gchar *arg;

				spec = g_string_new("%");

				/* flags */
				while (*p == '-' || *p == '+' || *p == ' ' ||
				       *p == '#' || *p == '0')
				{
					g_string_append_c(spec, *p);
					p++;
				}

				/* width */
				while (g_ascii_isdigit(*p)) {
					g_string_append_c(spec, *p);
					p++;
				}

				/* precision */
				if (*p == '.') {
					g_string_append_c(spec, *p);
					p++;
					while (g_ascii_isdigit(*p)) {
						g_string_append_c(spec, *p);
						p++;
					}
				}

				arg = get_next_arg(argv, argc, &arg_idx);

				switch (*p) {
				case 's':
					g_string_append_c(spec, 's');
					printf(spec->str, arg);
					break;
				case 'd':
				case 'i': {
					glong val;

					g_string_append(spec, "ld");
					val = strtol(arg, NULL, 0);
					printf(spec->str, val);
					break;
				}
				case 'u': {
					gulong val;

					g_string_append(spec, "lu");
					val = strtoul(arg, NULL, 0);
					printf(spec->str, val);
					break;
				}
				case 'o': {
					gulong val;

					g_string_append(spec, "lo");
					val = strtoul(arg, NULL, 0);
					printf(spec->str, val);
					break;
				}
				case 'x': {
					gulong val;

					g_string_append(spec, "lx");
					val = strtoul(arg, NULL, 0);
					printf(spec->str, val);
					break;
				}
				case 'X': {
					gulong val;

					g_string_append(spec, "lX");
					val = strtoul(arg, NULL, 0);
					printf(spec->str, val);
					break;
				}
				case 'f':
				case 'e':
				case 'g': {
					gdouble val;

					g_string_append_c(spec, *p);
					val = g_ascii_strtod(arg, NULL);
					printf(spec->str, val);
					break;
				}
				case 'c':
					putchar(arg[0]);
					break;
				default:
					/* unknown specifier — print literally */
					g_string_append_c(spec, *p);
					fputs(spec->str, stdout);
					break;
				}

				g_string_free(spec, TRUE);
			}
		}

		/* Reuse format if we consumed any args and there are more */
		has_args = (arg_idx > start_arg_idx && arg_idx < argc);
	} while (has_args);

	fflush(stdout);

	return 0;
}

#pragma GCC diagnostic pop

static void
bacon_printf_command_class_init(BaconPrintfCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_printf_command_run;
	cmd_class->get_name  = bacon_printf_command_get_name;
	cmd_class->get_usage = bacon_printf_command_get_usage;
	cmd_class->get_help  = bacon_printf_command_get_help;
}

static void
bacon_printf_command_init(BaconPrintfCommand *self)
{
	(void)self;
}

BaconPrintfCommand *
bacon_printf_command_new(void)
{
	return g_object_new(BACON_TYPE_PRINTF_COMMAND, NULL);
}

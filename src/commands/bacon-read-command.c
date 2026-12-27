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
 * The line is split at the characters of $IFS and the last NAME gets what
 * is left of it.  If no NAMEs supplied, the line is stored in $REPLY as it
 * is.  The status is 1 when the input ended before the line did.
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
#include <fcntl.h>
#include <termios.h>
#include <poll.h>
#include <errno.h>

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
	return "read [-rs] [-a array] [-d delim] [-n nchars] [-p prompt] [-t timeout] [-u fd] [name ...]";
}

static const gchar *
bacon_read_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Read a line from standard input and split into fields.";
}

/*
 * read_byte:
 *
 * One byte from @fd, or EOF.  What follows the line is for the
 * next command, and the descriptor may be another file by the next `read`,
 * so nothing may be buffered.
 */
static gint
read_byte(gint fd)
{
	guchar byte;
	gssize n;

	do {
		n = read(fd, &byte, 1);
	} while (n < 0 && errno == EINTR);
	return n == 1 ? byte : EOF;
}

/* A line that was read; quoted[i] is 1 where a backslash stood before
 * text[i], which then separates nothing. */
typedef struct {
	GString *text;
	GString *quoted;
	const gchar *ifs;
} Line;

static gboolean
is_separator(const Line *line, gsize i)
{
	return i < line->text->len && line->quoted->str[i] == 0 &&
	       line->text->str[i] != '\0' &&
	       strchr(line->ifs, line->text->str[i]) != NULL;
}

/* The position after the blanks of $IFS that start at @i. */
static gsize
skip_blanks(const Line *line, gsize i)
{
	while (is_separator(line, i) && strchr(" \t\n", line->text->str[i]) != NULL)
		i++;
	return i;
}

/*
 * next_field:
 * @i: (inout): where the field starts, and then where the next one does
 *
 * Returns: the position after the field
 */
static gsize
next_field(const Line *line, gsize *i)
{
	gsize end = *i;

	while (end < line->text->len && !is_separator(line, end))
		end++;
	*i = skip_blanks(line, end);
	/* Blanks around another separator belong to it. */
	if (is_separator(line, *i) && strchr(" \t\n", line->text->str[*i]) == NULL)
		*i = skip_blanks(line, *i + 1);
	return end;
}

/* Splits @line among the @names, which are not none. */
static void
assign_fields(BaconEnvironment *env, const Line *line, gchar **names)
{
	gsize i = skip_blanks(line, 0);

	for (; *names != NULL; names++) {
		gsize start = i;
		gsize end = next_field(line, &i);
		g_autofree gchar *value = NULL;

		if (names[1] == NULL && i < line->text->len) {
			/* more than one field is left: all of it, as written */
			end = line->text->len;
			while (end > start && is_separator(line, end - 1) &&
			       strchr(" \t\n", line->text->str[end - 1]) != NULL)
				end--;
		}
		value = g_strndup(line->text->str + start, end - start);
		bacon_environment_set(env, *names, value);
	}
}

/* Makes every field of @line an element of the array @name. */
static void
assign_array(BaconEnvironment *env, const Line *line, const gchar *name)
{
	g_autoptr(GPtrArray) fields = g_ptr_array_new_with_free_func(g_free);
	gsize i = skip_blanks(line, 0);

	while (i < line->text->len) {
		gsize start = i;
		gsize end = next_field(line, &i);

		g_ptr_array_add(fields, g_strndup(line->text->str + start, end - start));
	}
	bacon_environment_set_array(env, name, fields);
}

/* What is typed at @fd is not shown.  Returns: whether @before is to be put
 * back; what is no terminal shows nothing. */
static gboolean
hide_typing(gint fd, struct termios *before)
{
	struct termios hidden;

	if (tcgetattr(fd, before) != 0)
		return FALSE;
	hidden = *before;
	hidden.c_lflag &= ~(tcflag_t)ECHO;
	return tcsetattr(fd, TCSADRAIN, &hidden) == 0;
}

static gboolean
is_name(const gchar *text)
{
	return (g_ascii_isalpha(*text) || *text == '_') &&
	       text[strspn(text, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS "_")] == '\0';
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
	gint name;
	gint count = 0;
	gint ch = 0;
	gint fd = STDIN_FILENO;
	gint delimiter = '\n';
	guint rest = 0; /* bytes that are missing from a character */
	const gchar *array = NULL;
	gboolean escaped = FALSE;
	gboolean silent = FALSE;
	gboolean hidden;
	struct termios before;
	Line line;

	(void)cmd;
	(void)error;

	env = bacon_shell_get_environment(BACON_SHELL(shell));

	/* Parse options; they may be joined, as in -rp PROMPT */
	for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1] != '\0'; i++) {
		const gchar *p;

		if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		}
		for (p = argv[i] + 1; *p != '\0'; p++) {
			const gchar *value;

			if (*p == 'r') {
				raw = TRUE;
				continue;
			}
			if (*p == 's') {
				silent = TRUE;
				continue;
			}
			value = p[1] != '\0' ? p + 1 : i + 1 < argc ? argv[++i] : NULL;
			if (strchr("adnptu", *p) == NULL || value == NULL) {
				g_printerr("bacon: read: -%c: %s\n", *p,
				           value == NULL && strchr("adnptu", *p) != NULL ?
				           "option requires an argument" : "invalid option");
				return 2;
			}
			if (*p == 'p')
				prompt = value;
			else if (*p == 'a')
				array = value;
			else if (*p == 'd')
				delimiter = (guchar)*value; /* '' is a NUL */
			else if (*p == 'u')
				fd = atoi(value);
			else if (*p == 'n')
				nchars = atoi(value);
			else
				timeout_secs = atoi(value);
			break;
		}
	}

	if (array != NULL && !is_name(array)) {
		g_printerr("bacon: read: `%s': not a valid identifier\n", array);
		return 1;
	}
	if (fcntl(fd, F_GETFD) < 0) {
		g_printerr("bacon: read: %d: invalid file descriptor\n", fd);
		return 1;
	}
	for (name = i; name < argc; name++) {
		if (!is_name(argv[name])) {
			g_printerr("bacon: read: `%s': not a valid identifier\n", argv[name]);
			return 1;
		}
	}

	/* Print prompt */
	if (prompt != NULL) {
		fputs(prompt, stderr);
		fflush(stderr);
	}

	/* Handle timeout */
	if (timeout_secs >= 0) {
		struct pollfd pfd;

		pfd.fd = fd;
		pfd.events = POLLIN;

		if (poll(&pfd, 1, timeout_secs * 1000) <= 0)
			return 1; /* timeout or error */
	}

	hidden = silent && hide_typing(fd, &before);
	line.text = g_string_new(NULL);
	line.quoted = g_string_new(NULL);
	line.ifs = bacon_environment_get(env, "IFS");
	if (line.ifs == NULL)
		line.ifs = " \t\n";

	while ((nchars < 0 || count < nchars) && (ch = read_byte(fd)) != EOF) {
		/* -n counts characters, and the last one is read whole */
		if (rest > 0 && (ch & 0xC0) == 0x80)
			rest--;
		else
			rest = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : ch >= 0xC0 ? 1 : 0;
		if (rest == 0)
			count++;
		if (escaped) {
			escaped = FALSE;
			if (ch == '\n')
				continue; /* line continuation */
			g_string_append_c(line.quoted, 1);
		} else if (ch == delimiter) {
			break;
		} else if (ch == '\0') {
			continue; /* no variable can hold one */
		} else if (ch == '\\' && !raw) {
			escaped = TRUE;
			continue;
		} else {
			g_string_append_c(line.quoted, 0);
		}
		g_string_append_c(line.text, (gchar)ch);
	}

	if (hidden)
		tcsetattr(fd, TCSADRAIN, &before);

	/* A line that the input ended is assigned too, but the status tells. */
	if (array != NULL)
		assign_array(env, &line, array);
	else if (i >= argc)
		bacon_environment_set(env, "REPLY", line.text->str);
	else
		assign_fields(env, &line, argv + i);

	g_string_free(line.text, TRUE);
	g_string_free(line.quoted, TRUE);
	return ch == EOF ? 1 : 0;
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

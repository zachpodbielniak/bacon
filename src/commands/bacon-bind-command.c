/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-bind-command.c - bind builtin: manage readline key bindings */

#define BACON_COMPILATION
#include "bacon-bind-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-shell-private.h"

#include <stdio.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/keymaps.h>

/* rl_executing_keyseq is available in readline 8.0+ but may not be
 * declared in all header versions. */
extern char *rl_executing_keyseq;

/**
 * SECTION:bacon-bind-command
 * @title: BaconBindCommand
 * @short_description: The bind builtin
 *
 * Manages readline key bindings, including binding keys to readline
 * functions and to shell commands (bind -x).
 */

struct _BaconBindCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconBindCommand, bacon_bind_command, BACON_TYPE_COMMAND)

/* ---- bind -x dispatch mechanism ---- */

/* Hash table mapping key sequence (gchar *) -> command string (gchar *) */
static GHashTable *bind_x_table = NULL;

/* Shell pointer for executing bind -x commands */
static BaconShell *bind_x_shell = NULL;

/**
 * bind_x_dispatch:
 * @count: readline numeric argument (unused)
 * @key: the triggering key code (unused — we use rl_executing_keyseq)
 *
 * Single dispatcher for all bind -x bindings.  Looks up the currently
 * executing key sequence in the hash table and runs the associated
 * shell command.
 *
 * Returns: 0
 */
static int
bind_x_dispatch(int count, int key)
{
	const gchar *cmd;
	char *saved_line;
	int saved_point;

	(void)count;
	(void)key;

	if (bind_x_table == NULL || bind_x_shell == NULL)
		return 0;

	if (rl_executing_keyseq == NULL)
		return 0;

	cmd = g_hash_table_lookup(bind_x_table, rl_executing_keyseq);
	if (cmd == NULL)
		return 0;

	/* Save readline state */
	saved_line = rl_copy_text(0, rl_end);
	saved_point = rl_point;
	rl_save_prompt();
	rl_replace_line("", 0);
	rl_redisplay();

	/* Print newline so command output starts on a fresh line */
	fprintf(stdout, "\n");
	fflush(stdout);

	/* Execute the command */
	bacon_shell_run_script(bind_x_shell, cmd);

	/* Restore readline state */
	rl_restore_prompt();
	rl_replace_line(saved_line, 0);
	rl_point = saved_point;
	rl_forced_update_display();

	free(saved_line);

	return 0;
}

/**
 * ensure_bind_x_table:
 *
 * Lazily creates the bind -x hash table if it doesn't exist yet.
 */
static void
ensure_bind_x_table(void)
{
	if (bind_x_table == NULL) {
		bind_x_table = g_hash_table_new_full(g_str_hash, g_str_equal,
		                                     g_free, g_free);
	}
}

/**
 * parse_bind_x_arg:
 * @arg: the bind -x argument, e.g. '"\C-r":command'
 * @out_keyseq: (out) (transfer full): the key sequence
 * @out_command: (out) (transfer full): the command string
 *
 * Parses a bind -x argument of the form "keyseq":command.
 *
 * Returns: %TRUE on success, %FALSE on parse error
 */
static gboolean
parse_bind_x_arg(const gchar *arg, gchar **out_keyseq, gchar **out_command)
{
	const gchar *p;
	const gchar *keyseq_start;
	const gchar *keyseq_end;
	const gchar *cmd_start;

	p = arg;

	/* Skip leading whitespace */
	while (*p == ' ' || *p == '\t')
		p++;

	/* Expect opening quote */
	if (*p != '"' && *p != '\'')
		return FALSE;

	keyseq_start = p + 1;

	/* Find closing quote followed by colon */
	if (*p == '"') {
		keyseq_end = strchr(keyseq_start, '"');
	} else {
		keyseq_end = strchr(keyseq_start, '\'');
	}

	if (keyseq_end == NULL)
		return FALSE;

	/* The character after the closing quote must be ':' */
	if (*(keyseq_end + 1) != ':')
		return FALSE;

	cmd_start = keyseq_end + 2;

	/* Strip leading whitespace from command */
	while (*cmd_start == ' ' || *cmd_start == '\t')
		cmd_start++;

	/* Strip trailing whitespace from command */
	{
		gsize cmd_len;
		const gchar *cmd_end;

		cmd_len = strlen(cmd_start);
		cmd_end = cmd_start + cmd_len;
		while (cmd_end > cmd_start &&
		       (*(cmd_end - 1) == ' ' || *(cmd_end - 1) == '\t'))
			cmd_end--;

		*out_keyseq = g_strndup(keyseq_start,
		                        (gsize)(keyseq_end - keyseq_start));
		*out_command = g_strndup(cmd_start, (gsize)(cmd_end - cmd_start));
	}

	return TRUE;
}

/**
 * handle_bind_x:
 * @arg: the bind -x argument string
 * @shell: the shell instance
 *
 * Processes a bind -x '\"keyseq\":command' argument: stores the
 * binding in the hash table and registers the dispatcher with readline.
 *
 * Returns: 0 on success, 2 on error
 */
static gint
handle_bind_x(const gchar *arg, BaconShell *shell)
{
	gchar *keyseq = NULL;
	gchar *command = NULL;

	if (!parse_bind_x_arg(arg, &keyseq, &command)) {
		g_printerr("bind: -x: invalid argument: %s\n", arg);
		return 2;
	}

	ensure_bind_x_table();
	bind_x_shell = shell;

	/* Store/replace the binding */
	g_hash_table_replace(bind_x_table, keyseq, command);

	/* Bind the key sequence to our dispatcher */
	if (rl_bind_keyseq(keyseq, bind_x_dispatch) != 0) {
		g_printerr("bind: -x: failed to bind key sequence: %s\n", keyseq);
		return 2;
	}

	return 0;
}

/**
 * print_bindings_reusable:
 *
 * Prints all readline key bindings in a reusable format (-P flag).
 * Iterates over all named readline functions and prints their
 * key bindings in a format suitable for re-reading with bind.
 */
static void
print_bindings_reusable(void)
{
	const char **names;
	int i;

	names = (const char **)rl_funmap_names();
	if (names == NULL)
		return;

	for (i = 0; names[i] != NULL; i++) {
		rl_command_func_t *func;
		char **keyseqs;

		func = rl_named_function(names[i]);
		if (func == NULL)
			continue;

		keyseqs = rl_invoking_keyseqs_in_map(func, rl_get_keymap());
		if (keyseqs == NULL) {
			g_print("# %s (not bound)\n", names[i]);
			continue;
		}

		{
			int k;

			for (k = 0; keyseqs[k] != NULL; k++) {
				g_print("\"%s\": %s\n", keyseqs[k], names[i]);
				free(keyseqs[k]);
			}
			free(keyseqs);
		}
	}

	free(names);
}

static const gchar *
bacon_bind_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "bind";
}

static const gchar *
bacon_bind_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "bind [-m keymap] [-x '\"keyseq\":command'] [-lpP] ['keyseq:function-name']";
}

static const gchar *
bacon_bind_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Set or display readline key bindings and variables.";
}

static gint
bacon_bind_command_run(BaconCommand  *cmd,
                       gint          argc,
                       gchar       **argv,
                       gpointer      shell_ptr,
                       GError      **error)
{
	BaconShell *shell;
	Keymap saved_keymap = NULL;
	Keymap target_keymap = NULL;
	gboolean keymap_switched = FALSE;
	gint i;
	gint ret = 0;

	(void)cmd;
	(void)error;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;

	/*
	 * readline is only initialised by the interactive REPL
	 * (bacon_shell_run()), so under -c or a script every readline entry
	 * point below -- rl_function_dumper(), rl_funmap_names(),
	 * rl_get_keymap_by_name() -- walked uninitialised state and
	 * segfaulted.  rl_initialize() is safe to call more than once and
	 * does not touch the terminal, so make sure it has run.
	 */
	rl_initialize();

	if (argc < 2) {
		/* No arguments: print current bindings */
		rl_function_dumper(1);
		return 0;
	}

	/* First pass: check for -m keymap */
	for (i = 1; i < argc; i++) {
		if (g_strcmp0(argv[i], "-m") == 0) {
			i++;
			if (i >= argc) {
				g_printerr("bind: -m: missing keymap name\n");
				return 2;
			}
			target_keymap = rl_get_keymap_by_name(argv[i]);
			if (target_keymap == NULL) {
				g_printerr("bind: %s: unknown keymap name\n",
				           argv[i]);
				return 2;
			}
			saved_keymap = rl_get_keymap();
			rl_set_keymap(target_keymap);
			keymap_switched = TRUE;
		}
	}

	/* Second pass: process all other options and arguments */
	for (i = 1; i < argc; i++) {
		const gchar *arg;

		arg = argv[i];

		/* Skip -m and its argument (already processed) */
		if (g_strcmp0(arg, "-m") == 0) {
			i++;
			continue;
		}

		if (g_strcmp0(arg, "-x") == 0) {
			i++;
			if (i >= argc) {
				g_printerr("bind: -x: missing argument\n");
				ret = 2;
				break;
			}
			ret = handle_bind_x(argv[i], shell);
			if (ret != 0)
				break;
		} else if (g_strcmp0(arg, "-p") == 0) {
			rl_function_dumper(1);
		} else if (g_strcmp0(arg, "-P") == 0) {
			print_bindings_reusable();
		} else if (g_strcmp0(arg, "-l") == 0) {
			const char **names;
			int j;

			names = (const char **)rl_funmap_names();
			if (names != NULL) {
				for (j = 0; names[j] != NULL; j++)
					g_print("%s\n", names[j]);
				free(names);
			}
		} else if (arg[0] != '-') {
			/* Positional argument: 'keyseq:function-name' */
			if (rl_parse_and_bind((char *)arg) != 0) {
				g_printerr("bind: failed to bind: %s\n", arg);
				ret = 2;
				break;
			}
		} else {
			g_printerr("bind: %s: invalid option\n", arg);
			ret = 2;
			break;
		}
	}

	/* Restore original keymap if we switched */
	if (keymap_switched && saved_keymap != NULL)
		rl_set_keymap(saved_keymap);

	return ret;
}

static void
bacon_bind_command_class_init(BaconBindCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_bind_command_run;
	cmd_class->get_name  = bacon_bind_command_get_name;
	cmd_class->get_usage = bacon_bind_command_get_usage;
	cmd_class->get_help  = bacon_bind_command_get_help;
}

static void
bacon_bind_command_init(BaconBindCommand *self)
{
	(void)self;
}

BaconBindCommand *
bacon_bind_command_new(void)
{
	return g_object_new(BACON_TYPE_BIND_COMMAND, NULL);
}

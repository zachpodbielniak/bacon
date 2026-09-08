/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-set-command.c - set builtin: modify shell options */

#define BACON_COMPILATION
#include "bacon-set-command.h"
#include "../core/bacon-environment.h"
#include <stdlib.h>
#include "../bacon-types.h"
#include "../core/bacon-shell.h"

#include <stdio.h>
#include <string.h>
#include <readline/readline.h>

/**
 * SECTION:bacon-set-command
 * @title: BaconSetCommand
 * @short_description: The set builtin
 *
 * Modifies shell option flags via the BaconShell flags property.
 * All flag changes are immediately propagated to the shell.
 */

struct _BaconSetCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconSetCommand, bacon_set_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_set_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "set";
}

static const gchar *
bacon_set_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "set [-abCefhHmnoPuvx | -o option | +abCefhHmnoPuvx]";
}

static const gchar *
bacon_set_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Set or unset shell options and positional parameters.";
}

static void
print_option(const gchar *name, gboolean on)
{
	g_print("%-15s %s\n", name, on ? "on" : "off");
}

/**
 * bind_editing_mode:
 * @vi: %TRUE for vi mode, %FALSE for emacs mode
 *
 * Switches GNU readline's editing mode and active keymap.  Called both
 * at `set -o` time (so a live REPL switches immediately) and after
 * `rl_initialize()` via bacon_shell_apply_readline_editing_mode().
 */
static void
bind_editing_mode(gboolean vi)
{
	rl_initialize();
	rl_variable_bind("editing-mode", vi ? "vi" : "emacs");
	rl_set_keymap_from_edit_mode();
}

static void
list_all_options(BaconFlags flags)
{
	gboolean vi;
	gboolean emacs;

	/*
	 * Prefer the persisted shell flags so `set -o` in an RC file
	 * lists correctly even before readline has started.  Fall back
	 * to the live readline mode when the user has set neither.
	 */
	vi = (flags & BACON_FLAG_VI) != 0;
	emacs = (flags & BACON_FLAG_EMACS) != 0;
	if (vi) {
		emacs = FALSE;
	} else if (!emacs) {
		emacs = (rl_editing_mode != 0);
		vi = !emacs;
	}

	print_option("allexport",  (flags & BACON_FLAG_ALLEXPORT) != 0);
	print_option("checkjobs",  (flags & BACON_FLAG_CHECKJOBS) != 0);
	print_option("dotglob",    (flags & BACON_FLAG_DOTGLOB) != 0);
	print_option("emacs",      emacs);
	print_option("errexit",    (flags & BACON_FLAG_ERREXIT) != 0);
	print_option("extglob",    (flags & BACON_FLAG_EXTGLOB) != 0);
	print_option("failglob",   (flags & BACON_FLAG_FAILGLOB) != 0);
	print_option("globstar",   (flags & BACON_FLAG_GLOBSTAR) != 0);
	print_option("hashall",    (flags & BACON_FLAG_HASHALL) != 0);
	print_option("histexpand", (flags & BACON_FLAG_HISTEXPAND) != 0);
	print_option("ignoreeof",  (flags & BACON_FLAG_IGNOREEOF) != 0);
	print_option("lastpipe",   (flags & BACON_FLAG_LASTPIPE) != 0);
	print_option("monitor",    (flags & BACON_FLAG_MONITOR) != 0);
	print_option("nocaseglob", (flags & BACON_FLAG_NOCASEGLOB) != 0);
	print_option("noclobber",  (flags & BACON_FLAG_NOCLOBBER) != 0);
	print_option("noexec",     (flags & BACON_FLAG_NOEXEC) != 0);
	print_option("noglob",     (flags & BACON_FLAG_NOGLOB) != 0);
	print_option("notify",     (flags & BACON_FLAG_NOTIFY) != 0);
	print_option("nounset",    (flags & BACON_FLAG_NOUNSET) != 0);
	print_option("nullglob",   (flags & BACON_FLAG_NULLGLOB) != 0);
	print_option("physical",   (flags & BACON_FLAG_PHYSICAL) != 0);
	print_option("pipefail",   (flags & BACON_FLAG_PIPEFAIL) != 0);
	print_option("verbose",    (flags & BACON_FLAG_VERBOSE) != 0);
	print_option("vi",         vi);
	print_option("xtrace",     (flags & BACON_FLAG_XTRACE) != 0);
}

/* Map a long option name to its BaconFlags bit, or 0 if it's
 * a special option (vi/emacs) handled separately. */
static BaconFlags
flag_from_long_name(const gchar *name)
{
	static const struct { const gchar *name; BaconFlags flag; } map[] = {
		{ "allexport",  BACON_FLAG_ALLEXPORT },
		{ "checkjobs",  BACON_FLAG_CHECKJOBS },
		{ "dotglob",    BACON_FLAG_DOTGLOB },
		{ "errexit",    BACON_FLAG_ERREXIT },
		{ "extglob",    BACON_FLAG_EXTGLOB },
		{ "failglob",   BACON_FLAG_FAILGLOB },
		{ "globstar",   BACON_FLAG_GLOBSTAR },
		{ "hashall",    BACON_FLAG_HASHALL },
		{ "histexpand", BACON_FLAG_HISTEXPAND },
		{ "ignoreeof",  BACON_FLAG_IGNOREEOF },
		{ "lastpipe",   BACON_FLAG_LASTPIPE },
		{ "monitor",    BACON_FLAG_MONITOR },
		{ "nocaseglob", BACON_FLAG_NOCASEGLOB },
		{ "noclobber",  BACON_FLAG_NOCLOBBER },
		{ "noexec",     BACON_FLAG_NOEXEC },
		{ "noglob",     BACON_FLAG_NOGLOB },
		{ "notify",     BACON_FLAG_NOTIFY },
		{ "nounset",    BACON_FLAG_NOUNSET },
		{ "nullglob",   BACON_FLAG_NULLGLOB },
		{ "physical",   BACON_FLAG_PHYSICAL },
		{ "pipefail",   BACON_FLAG_PIPEFAIL },
		{ "verbose",    BACON_FLAG_VERBOSE },
		{ "xtrace",     BACON_FLAG_XTRACE },
		{ NULL, 0 }
	};
	gint j;

	for (j = 0; map[j].name != NULL; j++) {
		if (g_strcmp0(name, map[j].name) == 0)
			return map[j].flag;
	}
	return 0;
}

/* Map a short flag character to its BaconFlags bit. */
static BaconFlags
flag_from_short(gchar c)
{
	switch (c) {
	case 'a': return BACON_FLAG_ALLEXPORT;
	case 'b': return BACON_FLAG_NOTIFY;
	case 'C': return BACON_FLAG_NOCLOBBER;
	case 'e': return BACON_FLAG_ERREXIT;
	case 'f': return BACON_FLAG_NOGLOB;
	case 'h': return BACON_FLAG_HASHALL;
	case 'H': return BACON_FLAG_HISTEXPAND;
	case 'm': return BACON_FLAG_MONITOR;
	case 'n': return BACON_FLAG_NOEXEC;
	case 'P': return BACON_FLAG_PHYSICAL;
	case 'u': return BACON_FLAG_NOUNSET;
	case 'v': return BACON_FLAG_VERBOSE;
	case 'x': return BACON_FLAG_XTRACE;
	default:  return 0;
	}
}

static gint
bacon_set_command_run(BaconCommand  *cmd,
                     gint          argc,
                     gchar       **argv,
                     gpointer      shell_ptr,
                     GError      **error)
{
	BaconShell *shell;
	BaconFlags flags;
	gint i;

	(void)cmd;
	(void)error;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	flags = (shell != NULL) ? bacon_shell_get_flags(shell) : BACON_FLAG_NONE;

	if (argc < 2) {
		list_all_options(flags);
		return 0;
	}

	for (i = 1; i < argc; i++) {
		const gchar *arg;
		gboolean enable;

		arg = argv[i];

		/*
		 * `set -- a b c` replaces the positional parameters.  This
		 * was unimplemented: "--" fell through to the short-flag
		 * loop and was rejected as "set: --: invalid option", so
		 * there was no way to set $1..$N at all -- which in turn
		 * made shift and getopts untestable.
		 */
		if (g_strcmp0(arg, "--") == 0) {
			BaconEnvironment *env;
			gint  pi;
			gchar key[16];
			guint old_count;
			guint n_new;

			if (shell_ptr == NULL || !BACON_IS_SHELL(shell_ptr))
				return 0;

			env = bacon_shell_get_environment(BACON_SHELL(shell_ptr));

			/* Clear the previous set before installing the new. */
			old_count = 0;
			{
				const gchar *cnt;

				cnt = bacon_environment_get(env, "#");
				if (cnt != NULL)
					old_count = (guint)strtoul(cnt, NULL, 10);
			}
			for (pi = 1; pi <= (gint)old_count; pi++) {
				g_snprintf(key, sizeof(key), "%d", pi);
				bacon_environment_unset(env, key);
			}

			n_new = 0;
			for (pi = i + 1; pi < argc; pi++) {
				n_new++;
				g_snprintf(key, sizeof(key), "%u", n_new);
				bacon_environment_set(env, key, argv[pi]);
			}

			g_snprintf(key, sizeof(key), "%u", n_new);
			bacon_environment_set(env, "#", key);

			return 0;
		}

		if (arg[0] == '-') {
			enable = TRUE;
		} else if (arg[0] == '+') {
			enable = FALSE;
		} else {
			continue;
		}

		if (g_strcmp0(arg + 1, "o") == 0) {
			const gchar *opt;

			i++;
			if (i >= argc) {
				list_all_options(flags);
				return 0;
			}

			opt = argv[i];

			/*
			 * vi and emacs are mutually exclusive.  Persist the
			 * choice on BaconFlags so bacon_shell_run() can
			 * re-apply it after rl_initialize() wipes the
			 * live readline mode (RC files source first).
			 */
			if (g_strcmp0(opt, "vi") == 0) {
				if (enable) {
					flags |= BACON_FLAG_VI;
					flags &= ~BACON_FLAG_EMACS;
					bind_editing_mode(TRUE);
				} else {
					flags &= ~BACON_FLAG_VI;
					flags |= BACON_FLAG_EMACS;
					bind_editing_mode(FALSE);
				}
			} else if (g_strcmp0(opt, "emacs") == 0) {
				if (enable) {
					flags |= BACON_FLAG_EMACS;
					flags &= ~BACON_FLAG_VI;
					bind_editing_mode(FALSE);
				} else {
					flags &= ~BACON_FLAG_EMACS;
					flags |= BACON_FLAG_VI;
					bind_editing_mode(TRUE);
				}
			} else {
				BaconFlags bit;

				bit = flag_from_long_name(opt);
				if (bit == 0) {
					g_printerr("set: %s: invalid option name\n", opt);
					return 2;
				}
				if (enable)
					flags |= bit;
				else
					flags &= ~bit;
			}
			continue;
		}

		/* Short options: -e, -x, -u, etc. */
		{
			const gchar *p;

			for (p = arg + 1; *p != '\0'; p++) {
				BaconFlags bit;

				bit = flag_from_short(*p);
				if (bit == 0) {
					g_printerr("set: -%c: invalid option\n", *p);
					return 2;
				}
				if (enable)
					flags |= bit;
				else
					flags &= ~bit;
			}
		}
	}

	/* Propagate flags back to the shell */
	if (shell != NULL)
		bacon_shell_set_flags(shell, flags);

	return 0;
}

static void
bacon_set_command_class_init(BaconSetCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_set_command_run;
	cmd_class->get_name  = bacon_set_command_get_name;
	cmd_class->get_usage = bacon_set_command_get_usage;
	cmd_class->get_help  = bacon_set_command_get_help;
}

static void
bacon_set_command_init(BaconSetCommand *self)
{
	(void)self;
}

BaconSetCommand *
bacon_set_command_new(void)
{
	return g_object_new(BACON_TYPE_SET_COMMAND, NULL);
}

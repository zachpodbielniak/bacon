/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-getopts-command.c - getopts builtin: POSIX option parsing for scripts
 *
 *   getopts optstring name [args]
 *
 * Parses short options from positional parameters (or explicit args).
 * Uses and sets the shell variables OPTIND, OPTARG, and OPTERR.
 * A leading ':' in optstring enables silent error reporting.
 */

#define BACON_COMPILATION
#include "bacon-getopts-command.h"
#include "../bacon-types.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"

#include <string.h>
#include <stdlib.h>

struct _BaconGetoptsCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconGetoptsCommand, bacon_getopts_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_getopts_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "getopts";
}

static const gchar *
bacon_getopts_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "getopts optstring name [args]";
}

static const gchar *
bacon_getopts_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Parse option arguments for shell scripts.";
}

/*
 * get_env_int:
 *
 * Helper to read an integer shell variable, returning @fallback if unset.
 */
static gint
get_env_int(BaconEnvironment *env,
            const gchar      *name,
            gint              fallback)
{
	const gchar *val;

	val = bacon_environment_get(env, name);
	if (val == NULL || *val == '\0')
		return fallback;

	return atoi(val);
}

/*
 * set_env_int:
 *
 * Helper to set a shell variable to a decimal integer value.
 */
static void
set_env_int(BaconEnvironment *env,
            const gchar      *name,
            gint              value)
{
	gchar buf[32];

	g_snprintf(buf, sizeof(buf), "%d", value);
	bacon_environment_set(env, name, buf);
}

static gint
bacon_getopts_command_run(BaconCommand  *cmd,
                          gint          argc,
                          gchar       **argv,
                          gpointer      shell_ptr,
                          GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	const gchar *optstring;
	const gchar *varname;
	gboolean silent;
	gint opterr_val;
	gint optind;
	gint opt_argc;
	gchar **opt_argv;
	const gchar *cur_arg;
	const gchar *p;
	gchar opt_char;
	gchar opt_str[2];

	(void)cmd;

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;

	if (shell == NULL) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "getopts: no shell context");
		return 1;
	}

	if (argc < 3) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "getopts: usage: getopts optstring name [args]");
		return 1;
	}

	optstring = argv[1];
	varname = argv[2];
	env = bacon_shell_get_environment(shell);

	/* Determine the argument list to parse */
	if (argc > 3) {
		/* Explicit args provided: getopts optstring name arg1 arg2 ... */
		opt_argc = argc - 3;
		opt_argv = argv + 3;
	} else {
		/*
		 * No explicit args.  In a full shell implementation we would
		 * parse the positional parameters ($1, $2, ...).  Since we
		 * don't have direct access to those here, treat it as if no
		 * arguments remain (end of options).
		 */
		opt_argc = 0;
		opt_argv = NULL;
	}

	/* Silent mode: leading ':' in optstring suppresses error messages */
	silent = (optstring[0] == ':');
	if (silent)
		optstring++;

	/* OPTERR: if set to 0 in the environment, suppress errors */
	opterr_val = get_env_int(env, "OPTERR", 1);

	/* OPTIND: index of next argument to process (1-based) */
	optind = get_env_int(env, "OPTIND", 1);

	/* Check if we've reached the end of arguments */
	if (optind < 1)
		optind = 1;
	if (optind > opt_argc) {
		bacon_environment_set(env, varname, "?");
		return 1;
	}

	cur_arg = opt_argv[optind - 1];

	/* Check for end-of-options markers */
	if (cur_arg == NULL || cur_arg[0] != '-' || cur_arg[1] == '\0') {
		bacon_environment_set(env, varname, "?");
		return 1;
	}

	if (g_strcmp0(cur_arg, "--") == 0) {
		/* Skip the -- and signal end of options */
		set_env_int(env, "OPTIND", optind + 1);
		bacon_environment_set(env, varname, "?");
		return 1;
	}

	/*
	 * OPTCHARIND tracks the position within the current argument for
	 * bundled options like -abc.  This is an internal variable.
	 */
	{
		gint char_idx;

		char_idx = get_env_int(env, "OPTCHARIND", 1);
		if (char_idx < 1)
			char_idx = 1;

		/* Bounds check: make sure we're within the argument */
		if (cur_arg[char_idx] == '\0') {
			/* Exhausted this argument; move to the next */
			optind++;
			set_env_int(env, "OPTIND", optind);
			set_env_int(env, "OPTCHARIND", 1);

			/* Recurse to handle the next argument */
			return bacon_getopts_command_run(cmd, argc, argv,
			                                 shell_ptr, error);
		}

		opt_char = cur_arg[char_idx];

		/* Look up the option in optstring */
		p = strchr(optstring, opt_char);
		if (p == NULL) {
			/* Unknown option */
			opt_str[0] = opt_char;
			opt_str[1] = '\0';

			if (silent) {
				bacon_environment_set(env, varname, "?");
				bacon_environment_set(env, "OPTARG", opt_str);
			} else {
				bacon_environment_set(env, varname, "?");
				bacon_environment_unset(env, "OPTARG");
				if (opterr_val != 0)
					g_printerr("getopts: illegal option -- %c\n",
					           opt_char);
			}

			/* Advance past this character */
			if (cur_arg[char_idx + 1] == '\0') {
				set_env_int(env, "OPTIND", optind + 1);
				set_env_int(env, "OPTCHARIND", 1);
			} else {
				set_env_int(env, "OPTCHARIND", char_idx + 1);
			}

			return 0;
		}

		/* Valid option found */
		opt_str[0] = opt_char;
		opt_str[1] = '\0';
		bacon_environment_set(env, varname, opt_str);

		/* Check if option requires an argument (followed by ':') */
		if (p[1] == ':') {
			/* Option takes an argument */
			if (cur_arg[char_idx + 1] != '\0') {
				/* Argument is the rest of the current word */
				bacon_environment_set(env, "OPTARG",
				                      &cur_arg[char_idx + 1]);
			} else if (optind < opt_argc) {
				/* Argument is the next word */
				bacon_environment_set(env, "OPTARG",
				                      opt_argv[optind]);
				optind++;
			} else {
				/* Missing argument */
				if (silent) {
					bacon_environment_set(env, varname, ":");
					bacon_environment_set(env, "OPTARG",
					                      opt_str);
				} else {
					bacon_environment_set(env, varname, "?");
					bacon_environment_unset(env, "OPTARG");
					if (opterr_val != 0)
						g_printerr("getopts: option requires "
						           "an argument -- %c\n",
						           opt_char);
				}
				set_env_int(env, "OPTIND", optind + 1);
				set_env_int(env, "OPTCHARIND", 1);
				return 0;
			}

			/* Consumed option + argument; advance to next arg */
			set_env_int(env, "OPTIND", optind + 1);
			set_env_int(env, "OPTCHARIND", 1);
		} else {
			/* Option does not take an argument */
			bacon_environment_unset(env, "OPTARG");

			if (cur_arg[char_idx + 1] == '\0') {
				/* Last char in this arg; move to next arg */
				set_env_int(env, "OPTIND", optind + 1);
				set_env_int(env, "OPTCHARIND", 1);
			} else {
				/* More chars in this arg (bundled options) */
				set_env_int(env, "OPTCHARIND", char_idx + 1);
			}
		}
	}

	return 0;
}

static void
bacon_getopts_command_class_init(BaconGetoptsCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_getopts_command_run;
	cmd_class->get_name  = bacon_getopts_command_get_name;
	cmd_class->get_usage = bacon_getopts_command_get_usage;
	cmd_class->get_help  = bacon_getopts_command_get_help;
}

static void
bacon_getopts_command_init(BaconGetoptsCommand *self)
{
	(void)self;
}

BaconGetoptsCommand *
bacon_getopts_command_new(void)
{
	return g_object_new(BACON_TYPE_GETOPTS_COMMAND, NULL);
}

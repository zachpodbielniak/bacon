/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-false-command.c - false builtin: always return failure */

#define BACON_COMPILATION
#include "bacon-false-command.h"
#include "../bacon-types.h"

struct _BaconFalseCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconFalseCommand, bacon_false_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_false_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "false";
}

static const gchar *
bacon_false_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "false";
}

static const gchar *
bacon_false_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Return an unsuccessful (non-zero) exit status.";
}

static gint
bacon_false_command_run(BaconCommand  *cmd,
                        gint          argc,
                        gchar       **argv,
                        gpointer      shell,
                        GError      **error)
{
	(void)cmd;
	(void)argc;
	(void)argv;
	(void)shell;
	(void)error;

	return 1;
}

static void
bacon_false_command_class_init(BaconFalseCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_false_command_run;
	cmd_class->get_name  = bacon_false_command_get_name;
	cmd_class->get_usage = bacon_false_command_get_usage;
	cmd_class->get_help  = bacon_false_command_get_help;
}

static void
bacon_false_command_init(BaconFalseCommand *self)
{
	(void)self;
}

BaconFalseCommand *
bacon_false_command_new(void)
{
	return g_object_new(BACON_TYPE_FALSE_COMMAND, NULL);
}

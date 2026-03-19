/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-true-command.c - true builtin: always return success
 *
 * Also registered as ":" (colon no-op).
 */

#define BACON_COMPILATION
#include "bacon-true-command.h"
#include "../bacon-types.h"

struct _BaconTrueCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconTrueCommand, bacon_true_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_true_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "true";
}

static const gchar *
bacon_true_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "true";
}

static const gchar *
bacon_true_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Return a successful (zero) exit status.";
}

static gint
bacon_true_command_run(BaconCommand  *cmd,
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

	return 0;
}

static void
bacon_true_command_class_init(BaconTrueCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_true_command_run;
	cmd_class->get_name  = bacon_true_command_get_name;
	cmd_class->get_usage = bacon_true_command_get_usage;
	cmd_class->get_help  = bacon_true_command_get_help;
}

static void
bacon_true_command_init(BaconTrueCommand *self)
{
	(void)self;
}

BaconTrueCommand *
bacon_true_command_new(void)
{
	return g_object_new(BACON_TYPE_TRUE_COMMAND, NULL);
}

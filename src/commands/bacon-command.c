/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-command.c - Abstract base class for shell builtins */

#define BACON_COMPILATION
#include "bacon-command.h"
#include "../interfaces/bacon-executable.h"

/**
 * SECTION:bacon-command
 * @title: BaconCommand
 * @short_description: Abstract base class for builtin commands
 *
 * #BaconCommand is the abstract base class for all shell builtin
 * commands (cd, export, alias, etc.).  It implements the
 * #BaconExecutable interface so builtins can be dispatched through
 * the same pipeline machinery as external commands.
 *
 * Concrete builtins subclass #BaconCommand and implement the run(),
 * get_name(), get_usage(), and get_help() virtual methods.
 */

/* --- BaconExecutable interface implementation --- */

static gint
bacon_command_executable_execute(BaconExecutable  *executable,
                                gint             argc,
                                gchar          **argv,
                                GInputStream    *stdin_stream,
                                GOutputStream   *stdout_stream,
                                GOutputStream   *stderr_stream,
                                GError         **error)
{
    BaconCommand *self;

    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = BACON_COMMAND(executable);

    /*
     * The shell pointer is not available through the executable
     * interface directly.  Builtins that need the shell should
     * be invoked via bacon_command_run() which passes it explicitly.
     * When called through the executable interface we pass NULL.
     */
    return bacon_command_run(self, argc, argv, NULL, error);
}

static const gchar *
bacon_command_executable_get_name(BaconExecutable *executable)
{
    return bacon_command_get_name(BACON_COMMAND(executable));
}

static const gchar *
bacon_command_executable_get_description(BaconExecutable *executable)
{
    return bacon_command_get_help(BACON_COMMAND(executable));
}

static gboolean
bacon_command_executable_supports_pipe_input(BaconExecutable *executable)
{
    (void)executable;
    return FALSE;
}

static void
bacon_command_executable_iface_init(BaconExecutableInterface *iface)
{
    iface->execute             = bacon_command_executable_execute;
    iface->get_name            = bacon_command_executable_get_name;
    iface->get_description     = bacon_command_executable_get_description;
    iface->supports_pipe_input = bacon_command_executable_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_ABSTRACT_TYPE_WITH_CODE(BaconCommand, bacon_command, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_EXECUTABLE,
                          bacon_command_executable_iface_init))

/* --- default vfunc implementations --- */

static gint
bacon_command_real_run(BaconCommand  *self,
                      gint          argc,
                      gchar       **argv,
                      gpointer      shell,
                      GError      **error)
{
    (void)self;
    (void)argc;
    (void)argv;
    (void)shell;
    (void)error;
    return 1;
}

static const gchar *
bacon_command_real_get_name(BaconCommand *self)
{
    (void)self;
    return "unknown";
}

static const gchar *
bacon_command_real_get_usage(BaconCommand *self)
{
    (void)self;
    return "";
}

static const gchar *
bacon_command_real_get_help(BaconCommand *self)
{
    (void)self;
    return "";
}

/* --- class and instance init --- */

static void
bacon_command_class_init(BaconCommandClass *klass)
{
    klass->run       = bacon_command_real_run;
    klass->get_name  = bacon_command_real_get_name;
    klass->get_usage = bacon_command_real_get_usage;
    klass->get_help  = bacon_command_real_get_help;
}

static void
bacon_command_init(BaconCommand *self)
{
    (void)self;
}

/* --- public API --- */

gint
bacon_command_run(BaconCommand  *self,
                 gint          argc,
                 gchar       **argv,
                 gpointer      shell,
                 GError      **error)
{
    BaconCommandClass *klass;

    g_return_val_if_fail(BACON_IS_COMMAND(self), 1);
    g_return_val_if_fail(error == NULL || *error == NULL, 1);

    klass = BACON_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->run != NULL, 1);

    return klass->run(self, argc, argv, shell, error);
}

const gchar *
bacon_command_get_name(BaconCommand *self)
{
    BaconCommandClass *klass;

    g_return_val_if_fail(BACON_IS_COMMAND(self), NULL);

    klass = BACON_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_name != NULL, NULL);

    return klass->get_name(self);
}

const gchar *
bacon_command_get_usage(BaconCommand *self)
{
    BaconCommandClass *klass;

    g_return_val_if_fail(BACON_IS_COMMAND(self), NULL);

    klass = BACON_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_usage != NULL, NULL);

    return klass->get_usage(self);
}

const gchar *
bacon_command_get_help(BaconCommand *self)
{
    BaconCommandClass *klass;

    g_return_val_if_fail(BACON_IS_COMMAND(self), NULL);

    klass = BACON_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_help != NULL, NULL);

    return klass->get_help(self);
}

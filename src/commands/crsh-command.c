/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-command.c - Abstract base class for shell builtins */

#define CRSH_COMPILATION
#include "crsh-command.h"
#include "../interfaces/crsh-executable.h"

/**
 * SECTION:crsh-command
 * @title: CrshCommand
 * @short_description: Abstract base class for builtin commands
 *
 * #CrshCommand is the abstract base class for all shell builtin
 * commands (cd, export, alias, etc.).  It implements the
 * #CrshExecutable interface so builtins can be dispatched through
 * the same pipeline machinery as external commands.
 *
 * Concrete builtins subclass #CrshCommand and implement the run(),
 * get_name(), get_usage(), and get_help() virtual methods.
 */

/* --- CrshExecutable interface implementation --- */

static gint
crsh_command_executable_execute(CrshExecutable  *executable,
                                gint             argc,
                                gchar          **argv,
                                GInputStream    *stdin_stream,
                                GOutputStream   *stdout_stream,
                                GOutputStream   *stderr_stream,
                                GError         **error)
{
    CrshCommand *self;

    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = CRSH_COMMAND(executable);

    /*
     * The shell pointer is not available through the executable
     * interface directly.  Builtins that need the shell should
     * be invoked via crsh_command_run() which passes it explicitly.
     * When called through the executable interface we pass NULL.
     */
    return crsh_command_run(self, argc, argv, NULL, error);
}

static const gchar *
crsh_command_executable_get_name(CrshExecutable *executable)
{
    return crsh_command_get_name(CRSH_COMMAND(executable));
}

static const gchar *
crsh_command_executable_get_description(CrshExecutable *executable)
{
    return crsh_command_get_help(CRSH_COMMAND(executable));
}

static gboolean
crsh_command_executable_supports_pipe_input(CrshExecutable *executable)
{
    (void)executable;
    return FALSE;
}

static void
crsh_command_executable_iface_init(CrshExecutableInterface *iface)
{
    iface->execute             = crsh_command_executable_execute;
    iface->get_name            = crsh_command_executable_get_name;
    iface->get_description     = crsh_command_executable_get_description;
    iface->supports_pipe_input = crsh_command_executable_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_ABSTRACT_TYPE_WITH_CODE(CrshCommand, crsh_command, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_EXECUTABLE,
                          crsh_command_executable_iface_init))

/* --- default vfunc implementations --- */

static gint
crsh_command_real_run(CrshCommand  *self,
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
crsh_command_real_get_name(CrshCommand *self)
{
    (void)self;
    return "unknown";
}

static const gchar *
crsh_command_real_get_usage(CrshCommand *self)
{
    (void)self;
    return "";
}

static const gchar *
crsh_command_real_get_help(CrshCommand *self)
{
    (void)self;
    return "";
}

/* --- class and instance init --- */

static void
crsh_command_class_init(CrshCommandClass *klass)
{
    klass->run       = crsh_command_real_run;
    klass->get_name  = crsh_command_real_get_name;
    klass->get_usage = crsh_command_real_get_usage;
    klass->get_help  = crsh_command_real_get_help;
}

static void
crsh_command_init(CrshCommand *self)
{
    (void)self;
}

/* --- public API --- */

gint
crsh_command_run(CrshCommand  *self,
                 gint          argc,
                 gchar       **argv,
                 gpointer      shell,
                 GError      **error)
{
    CrshCommandClass *klass;

    g_return_val_if_fail(CRSH_IS_COMMAND(self), 1);
    g_return_val_if_fail(error == NULL || *error == NULL, 1);

    klass = CRSH_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->run != NULL, 1);

    return klass->run(self, argc, argv, shell, error);
}

const gchar *
crsh_command_get_name(CrshCommand *self)
{
    CrshCommandClass *klass;

    g_return_val_if_fail(CRSH_IS_COMMAND(self), NULL);

    klass = CRSH_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_name != NULL, NULL);

    return klass->get_name(self);
}

const gchar *
crsh_command_get_usage(CrshCommand *self)
{
    CrshCommandClass *klass;

    g_return_val_if_fail(CRSH_IS_COMMAND(self), NULL);

    klass = CRSH_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_usage != NULL, NULL);

    return klass->get_usage(self);
}

const gchar *
crsh_command_get_help(CrshCommand *self)
{
    CrshCommandClass *klass;

    g_return_val_if_fail(CRSH_IS_COMMAND(self), NULL);

    klass = CRSH_COMMAND_GET_CLASS(self);
    g_return_val_if_fail(klass->get_help != NULL, NULL);

    return klass->get_help(self);
}

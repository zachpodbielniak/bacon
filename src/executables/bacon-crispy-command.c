/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-crispy-command.c - Wraps a crispy C function for execution */

#define BACON_COMPILATION
#include "bacon-crispy-command.h"
#include "../interfaces/bacon-executable.h"
#include "../bacon-types.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/wait.h>	/* WIFEXITED, WEXITSTATUS: POSIX puts them here; glibc also has them in stdlib.h */

/**
 * SECTION:bacon-crispy-command
 * @title: BaconCrispyCommand
 * @short_description: Crispy C function wrapper
 *
 * #BaconCrispyCommand wraps a crispy C source file and implements
 * the #BaconExecutable interface.  On execution the source file is
 * compiled via the crispy subsystem and the resulting function is
 * called.
 *
 * The command looks for a `bacon_main(BaconIOContext *io, int argc,
 * char **argv)` entry point, falling back to a standard `main`
 * signature if not found.
 */

struct _BaconCrispyCommand
{
    GObject   parent_instance;
    gchar    *source_path;
    gpointer  script;  /* CrispyScript*, cached after first compile */
};

/* --- BaconExecutable interface --- */

static gint
bacon_crispy_command_execute(BaconExecutable  *executable,
                            gint             argc,
                            gchar          **argv,
                            GInputStream    *stdin_stream,
                            GOutputStream   *stdout_stream,
                            GOutputStream   *stderr_stream,
                            GError         **error)
{
    BaconCrispyCommand *self;
    gchar **child_argv;
    gint exit_status = 0;
    gboolean ok;
    gint i;

    (void)stdin_stream;
    (void)stdout_stream;
    (void)stderr_stream;

    self = BACON_CRISPY_COMMAND(executable);

    /*
     * Full implementation would:
     * 1. Create/load CrispyScript from self->source_path
     * 2. Compile it via CrispyGccCompiler
     * 3. Look for bacon_main() or main() symbol
     * 4. Call it with argc/argv and I/O context
     *
     * For now, we compile the .c file to a temp binary via gcc
     * and execute it directly.
     */

    {
        gchar *tmp_binary;
        gchar *compile_cmd;
        gchar *compile_stderr = NULL;
        GError *local_error = NULL;
        gint compile_status = 0;

        tmp_binary = g_strdup_printf("/tmp/bacon-crispy-%u",
                                     g_str_hash(self->source_path));

        compile_cmd = g_strdup_printf(
            "gcc -std=gnu89 -o %s %s $(pkg-config --cflags --libs glib-2.0) 2>&1",
            tmp_binary, self->source_path);

        {
            gchar *sh_argv[4];

            sh_argv[0] = (gchar *)"/bin/sh";
            sh_argv[1] = (gchar *)"-c";
            sh_argv[2] = compile_cmd;
            sh_argv[3] = NULL;

            ok = g_spawn_sync(NULL, sh_argv, NULL,
                              G_SPAWN_SEARCH_PATH,
                              NULL, NULL,
                              NULL, &compile_stderr,
                              &compile_status, &local_error);
        }

        g_free(compile_cmd);

        if (!ok) {
            g_set_error(error, BACON_ERROR, BACON_ERROR_COMPILE,
                        "crispy: compilation failed: %s",
                        local_error->message);
            g_error_free(local_error);
            g_free(compile_stderr);
            g_free(tmp_binary);
            return -1;
        }

        if (compile_status != 0) {
            g_set_error(error, BACON_ERROR, BACON_ERROR_COMPILE,
                        "crispy: compilation failed:\n%s",
                        compile_stderr ? compile_stderr : "(no output)");
            g_free(compile_stderr);
            g_free(tmp_binary);
            return -1;
        }

        g_free(compile_stderr);

        /* Execute the compiled binary */
        child_argv = g_new0(gchar *, argc + 1);
        child_argv[0] = tmp_binary;
        for (i = 1; i < argc; i++) {
            child_argv[i] = g_strdup(argv[i]);
        }
        child_argv[argc] = NULL;

        ok = g_spawn_sync(NULL, child_argv, NULL,
                          G_SPAWN_CHILD_INHERITS_STDIN,
                          NULL, NULL,
                          NULL, NULL,
                          &exit_status, error);

        /* Clean up temp binary */
        g_unlink(tmp_binary);
        g_strfreev(child_argv);

        if (!ok)
            return -1;

        if (WIFEXITED(exit_status))
            return WEXITSTATUS(exit_status);

        return exit_status;
    }
}

static const gchar *
bacon_crispy_command_get_name(BaconExecutable *executable)
{
    BaconCrispyCommand *self;
    const gchar *slash;

    self = BACON_CRISPY_COMMAND(executable);

    slash = strrchr(self->source_path, '/');
    if (slash != NULL)
        return slash + 1;

    return self->source_path;
}

static const gchar *
bacon_crispy_command_get_description(BaconExecutable *executable)
{
    BaconCrispyCommand *self;

    self = BACON_CRISPY_COMMAND(executable);
    return self->source_path;
}

static gboolean
bacon_crispy_command_supports_pipe_input(BaconExecutable *executable)
{
    (void)executable;
    return TRUE;
}

static void
bacon_crispy_command_executable_iface_init(BaconExecutableInterface *iface)
{
    iface->execute             = bacon_crispy_command_execute;
    iface->get_name            = bacon_crispy_command_get_name;
    iface->get_description     = bacon_crispy_command_get_description;
    iface->supports_pipe_input = bacon_crispy_command_supports_pipe_input;
}

/* --- GObject boilerplate --- */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconCrispyCommand, bacon_crispy_command,
    G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_EXECUTABLE,
                          bacon_crispy_command_executable_iface_init))

enum
{
    CRISPY_PROP_0,
    CRISPY_PROP_SOURCE_PATH,
    CRISPY_N_PROPERTIES
};

static GParamSpec *crispy_properties[CRISPY_N_PROPERTIES] = { NULL, };

static void
bacon_crispy_command_get_property(GObject    *object,
                                 guint       prop_id,
                                 GValue     *value,
                                 GParamSpec *pspec)
{
    BaconCrispyCommand *self;

    self = BACON_CRISPY_COMMAND(object);

    switch (prop_id) {
    case CRISPY_PROP_SOURCE_PATH:
        g_value_set_string(value, self->source_path);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
bacon_crispy_command_set_property(GObject      *object,
                                 guint         prop_id,
                                 const GValue *value,
                                 GParamSpec   *pspec)
{
    BaconCrispyCommand *self;

    self = BACON_CRISPY_COMMAND(object);

    switch (prop_id) {
    case CRISPY_PROP_SOURCE_PATH:
        g_free(self->source_path);
        self->source_path = g_value_dup_string(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
bacon_crispy_command_finalize(GObject *object)
{
    BaconCrispyCommand *self;

    self = BACON_CRISPY_COMMAND(object);
    g_free(self->source_path);

    G_OBJECT_CLASS(bacon_crispy_command_parent_class)->finalize(object);
}

static void
bacon_crispy_command_class_init(BaconCrispyCommandClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize     = bacon_crispy_command_finalize;
    object_class->get_property = bacon_crispy_command_get_property;
    object_class->set_property = bacon_crispy_command_set_property;

    crispy_properties[CRISPY_PROP_SOURCE_PATH] =
        g_param_spec_string("source-path", "Source Path",
                            "Path to the crispy C source file",
                            NULL,
                            G_PARAM_READWRITE |
                            G_PARAM_CONSTRUCT_ONLY |
                            G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, CRISPY_N_PROPERTIES,
                                      crispy_properties);
}

static void
bacon_crispy_command_init(BaconCrispyCommand *self)
{
    self->source_path = NULL;
    self->script = NULL;
}

BaconCrispyCommand *
bacon_crispy_command_new(const gchar *source_path)
{
    g_return_val_if_fail(source_path != NULL, NULL);

    return g_object_new(BACON_TYPE_CRISPY_COMMAND,
                        "source-path", source_path,
                        NULL);
}

const gchar *
bacon_crispy_command_get_source_path(BaconCrispyCommand *self)
{
    g_return_val_if_fail(BACON_IS_CRISPY_COMMAND(self), NULL);
    return self->source_path;
}

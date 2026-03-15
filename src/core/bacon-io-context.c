/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-io-context.c - I/O context implementation */

#define BACON_COMPILATION
#include "bacon-io-context.h"

#include <stdarg.h>
#include <string.h>

/**
 * SECTION:bacon-io-context
 * @title: BaconIoContext
 * @short_description: I/O wrapper for in-process commands
 *
 * #BaconIoContext provides a convenient wrapper around GIO streams
 * for use by shell builtins and Crispy functions that run in-process.
 * It offers line-oriented reading, formatted writing, and iteration
 * helpers.
 */

typedef struct _BaconIoContextPrivate BaconIoContextPrivate;

struct _BaconIoContextPrivate
{
    GInputStream  *in;
    GOutputStream *out;
    GOutputStream *err;

    /* Buffered reader wrapping the input stream */
    GDataInputStream *data_in;
};

struct _BaconIoContext
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconIoContext, bacon_io_context, G_TYPE_OBJECT)

static void
bacon_io_context_dispose(GObject *object)
{
    BaconIoContextPrivate *priv;

    priv = bacon_io_context_get_instance_private(BACON_IO_CONTEXT(object));

    g_clear_object(&priv->data_in);
    g_clear_object(&priv->in);
    g_clear_object(&priv->out);
    g_clear_object(&priv->err);

    G_OBJECT_CLASS(bacon_io_context_parent_class)->dispose(object);
}

static void
bacon_io_context_class_init(BaconIoContextClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = bacon_io_context_dispose;
}

static void
bacon_io_context_init(BaconIoContext *self)
{
    (void)self;
}

BaconIoContext *
bacon_io_context_new(GInputStream  *in_stream,
                     GOutputStream *out_stream,
                     GOutputStream *err_stream)
{
    BaconIoContext *self;
    BaconIoContextPrivate *priv;

    self = g_object_new(BACON_TYPE_IO_CONTEXT, NULL);
    priv = bacon_io_context_get_instance_private(self);

    if (in_stream != NULL) {
        priv->in = g_object_ref(in_stream);
        priv->data_in = g_data_input_stream_new(in_stream);
    }
    if (out_stream != NULL) {
        priv->out = g_object_ref(out_stream);
    }
    if (err_stream != NULL) {
        priv->err = g_object_ref(err_stream);
    }

    return self;
}

gchar *
bacon_io_context_read_line(BaconIoContext *self)
{
    BaconIoContextPrivate *priv;
    gchar *line;
    gsize length;
    GError *error = NULL;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), NULL);

    priv = bacon_io_context_get_instance_private(self);

    if (priv->data_in == NULL)
        return NULL;

    line = g_data_input_stream_read_line(priv->data_in, &length,
                                          NULL, &error);
    if (error != NULL) {
        g_warning("bacon_io_context_read_line: %s", error->message);
        g_error_free(error);
        return NULL;
    }

    return line;
}

gchar *
bacon_io_context_read_all(BaconIoContext *self)
{
    BaconIoContextPrivate *priv;
    GByteArray *buf;
    guint8 tmp[4096];
    gssize n;
    GError *error = NULL;
    gchar *result;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), NULL);

    priv = bacon_io_context_get_instance_private(self);

    if (priv->in == NULL)
        return NULL;

    buf = g_byte_array_new();

    for (;;) {
        n = g_input_stream_read(priv->in, tmp, sizeof(tmp),
                                 NULL, &error);
        if (n < 0) {
            g_warning("bacon_io_context_read_all: %s", error->message);
            g_error_free(error);
            g_byte_array_free(buf, TRUE);
            return NULL;
        }
        if (n == 0)
            break;
        g_byte_array_append(buf, tmp, (guint)n);
    }

    /* NUL-terminate */
    g_byte_array_append(buf, (const guint8 *)"\0", 1);
    result = (gchar *)g_byte_array_free(buf, FALSE);

    return result;
}

gboolean
bacon_io_context_write(BaconIoContext *self,
                       const gchar   *data,
                       gssize         len)
{
    BaconIoContextPrivate *priv;
    gsize bytes_written;
    GError *error = NULL;
    gboolean ok;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), FALSE);
    g_return_val_if_fail(data != NULL, FALSE);

    priv = bacon_io_context_get_instance_private(self);

    if (priv->out == NULL) {
        g_warning("bacon_io_context_write: no output stream");
        return FALSE;
    }

    if (len < 0)
        len = (gssize)strlen(data);

    ok = g_output_stream_write_all(priv->out, data, (gsize)len,
                                    &bytes_written, NULL, &error);
    if (!ok) {
        g_warning("bacon_io_context_write: %s", error->message);
        g_error_free(error);
        return FALSE;
    }

    return TRUE;
}

gboolean
bacon_io_context_printf(BaconIoContext *self,
                        const gchar   *format,
                        ...)
{
    va_list args;
    gchar *text;
    gboolean ok;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), FALSE);
    g_return_val_if_fail(format != NULL, FALSE);

    va_start(args, format);
    text = g_strdup_vprintf(format, args);
    va_end(args);

    ok = bacon_io_context_write(self, text, -1);
    g_free(text);

    return ok;
}

void
bacon_io_context_foreach_line(BaconIoContext            *self,
                              BaconIoContextForeachFunc  callback,
                              gpointer                  user_data)
{
    gchar *line;

    g_return_if_fail(BACON_IS_IO_CONTEXT(self));
    g_return_if_fail(callback != NULL);

    while ((line = bacon_io_context_read_line(self)) != NULL) {
        gboolean cont;

        cont = callback(line, user_data);
        g_free(line);

        if (!cont)
            break;
    }
}

GInputStream *
bacon_io_context_get_input_stream(BaconIoContext *self)
{
    BaconIoContextPrivate *priv;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), NULL);

    priv = bacon_io_context_get_instance_private(self);
    return priv->in;
}

GOutputStream *
bacon_io_context_get_output_stream(BaconIoContext *self)
{
    BaconIoContextPrivate *priv;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), NULL);

    priv = bacon_io_context_get_instance_private(self);
    return priv->out;
}

GOutputStream *
bacon_io_context_get_error_stream(BaconIoContext *self)
{
    BaconIoContextPrivate *priv;

    g_return_val_if_fail(BACON_IS_IO_CONTEXT(self), NULL);

    priv = bacon_io_context_get_instance_private(self);
    return priv->err;
}

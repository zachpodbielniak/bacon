/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-config.c - Shell configuration management */

#define BACON_COMPILATION
#include "bacon-config.h"
#include "../bacon-types.h"

#include <string.h>
#include <stdlib.h>

/**
 * SECTION:bacon-config
 * @title: BaconConfig
 * @short_description: Configuration management
 *
 * #BaconConfig loads and manages shell configuration from XDG-compliant
 * paths.  It provides a simple key-value store with typed accessors and
 * sensible defaults for all built-in settings.
 */

#define DEFAULT_HISTORY_SIZE 10000
#define DEFAULT_PROMPT_FORMAT "\\u@\\h:\\w\\$ "

typedef struct _BaconConfigPrivate BaconConfigPrivate;

struct _BaconConfigPrivate
{
    gchar       *config_dir;
    guint        history_size;
    gchar       *prompt_format;
    GPtrArray   *module_paths;   /* (element-type gchar*) */
    GHashTable  *settings;       /* gchar* -> gchar* */
};

struct _BaconConfig
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(BaconConfig, bacon_config, G_TYPE_OBJECT)

static void
bacon_config_finalize(GObject *object)
{
    BaconConfigPrivate *priv;

    priv = bacon_config_get_instance_private(BACON_CONFIG(object));

    g_free(priv->config_dir);
    g_free(priv->prompt_format);
    g_ptr_array_unref(priv->module_paths);
    g_hash_table_destroy(priv->settings);

    G_OBJECT_CLASS(bacon_config_parent_class)->finalize(object);
}

static void
bacon_config_class_init(BaconConfigClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = bacon_config_finalize;
}

static void
bacon_config_init(BaconConfig *self)
{
    BaconConfigPrivate *priv;
    const gchar *xdg_config;

    priv = bacon_config_get_instance_private(self);

    /* Determine config directory */
    xdg_config = g_get_user_config_dir();
    priv->config_dir = g_build_filename(xdg_config, "bacon", NULL);

    /* Defaults */
    priv->history_size = DEFAULT_HISTORY_SIZE;
    priv->prompt_format = g_strdup(DEFAULT_PROMPT_FORMAT);

    priv->module_paths = g_ptr_array_new_with_free_func(g_free);

    /* Default module search paths */
#ifdef BACON_MODULEDIR
    g_ptr_array_add(priv->module_paths, g_strdup(BACON_MODULEDIR));
#endif

    {
        gchar *user_module_dir;

        user_module_dir = g_build_filename(g_get_home_dir(), ".bacon",
                                            "modules", NULL);
        g_ptr_array_add(priv->module_paths, user_module_dir);
    }

#ifdef BACON_DEV_MODULE_DIR
    g_ptr_array_add(priv->module_paths, g_strdup(BACON_DEV_MODULE_DIR));
#endif

    priv->settings = g_hash_table_new_full(g_str_hash, g_str_equal,
                                            g_free, g_free);
}

BaconConfig *
bacon_config_new(void)
{
    return g_object_new(BACON_TYPE_CONFIG, NULL);
}

/**
 * parse_key_value_file:
 * @self: a #BaconConfig
 * @contents: file contents to parse
 *
 * Parses a simple KEY=VALUE configuration file.  Blank lines and
 * lines starting with '#' are ignored.  Values may be optionally
 * quoted with double quotes.
 */
static void
parse_key_value_file(BaconConfig *self, const gchar *contents)
{
    BaconConfigPrivate *priv;
    gchar **lines;
    gchar **p;

    priv = bacon_config_get_instance_private(self);
    lines = g_strsplit(contents, "\n", -1);

    for (p = lines; *p != NULL; p++) {
        gchar *line;
        gchar *eq;
        gchar *key;
        gchar *value;
        gsize vlen;

        line = g_strstrip(*p);

        /* Skip empty lines and comments */
        if (line[0] == '\0' || line[0] == '#')
            continue;

        eq = strchr(line, '=');
        if (eq == NULL)
            continue;

        key = g_strndup(line, (gsize)(eq - line));
        g_strstrip(key);

        value = g_strdup(eq + 1);
        g_strstrip(value);

        /* Strip optional quotes */
        vlen = strlen(value);
        if (vlen >= 2 && value[0] == '"' && value[vlen - 1] == '"') {
            gchar *unquoted;

            unquoted = g_strndup(value + 1, vlen - 2);
            g_free(value);
            value = unquoted;
        }

        /* Apply well-known keys */
        if (g_strcmp0(key, "history_size") == 0) {
            gint64 val;

            val = g_ascii_strtoll(value, NULL, 10);
            if (val > 0)
                priv->history_size = (guint)val;
        } else if (g_strcmp0(key, "prompt_format") == 0) {
            g_free(priv->prompt_format);
            priv->prompt_format = g_strdup(value);
        } else if (g_strcmp0(key, "module_path") == 0) {
            g_ptr_array_add(priv->module_paths, g_strdup(value));
        }

        /* Store in generic settings table */
        g_hash_table_replace(priv->settings, key, value);
    }

    g_strfreev(lines);
}

gboolean
bacon_config_load(BaconConfig   *self,
                  const gchar  *path,
                  GError      **error)
{
    gchar *contents;

    g_return_val_if_fail(BACON_IS_CONFIG(self), FALSE);
    g_return_val_if_fail(path != NULL, FALSE);
    g_return_val_if_fail(error == NULL || *error == NULL, FALSE);

    /* If file doesn't exist, keep defaults */
    if (!g_file_test(path, G_FILE_TEST_EXISTS))
        return TRUE;

    if (!g_file_get_contents(path, &contents, NULL, error))
        return FALSE;

    parse_key_value_file(self, contents);
    g_free(contents);

    return TRUE;
}

const gchar *
bacon_config_get_string(BaconConfig  *self,
                        const gchar *key)
{
    BaconConfigPrivate *priv;

    g_return_val_if_fail(BACON_IS_CONFIG(self), NULL);
    g_return_val_if_fail(key != NULL, NULL);

    priv = bacon_config_get_instance_private(self);

    return g_hash_table_lookup(priv->settings, key);
}

gint
bacon_config_get_int(BaconConfig  *self,
                     const gchar *key)
{
    const gchar *val;

    val = bacon_config_get_string(self, key);
    if (val == NULL)
        return 0;

    return (gint)g_ascii_strtoll(val, NULL, 10);
}

gboolean
bacon_config_get_bool(BaconConfig  *self,
                      const gchar *key)
{
    const gchar *val;

    val = bacon_config_get_string(self, key);
    if (val == NULL)
        return FALSE;

    if (g_ascii_strcasecmp(val, "true") == 0 ||
        g_ascii_strcasecmp(val, "yes") == 0 ||
        g_ascii_strcasecmp(val, "1") == 0)
        return TRUE;

    return FALSE;
}

void
bacon_config_set(BaconConfig  *self,
                 const gchar *key,
                 const gchar *value)
{
    BaconConfigPrivate *priv;

    g_return_if_fail(BACON_IS_CONFIG(self));
    g_return_if_fail(key != NULL);
    g_return_if_fail(value != NULL);

    priv = bacon_config_get_instance_private(self);

    g_hash_table_replace(priv->settings, g_strdup(key), g_strdup(value));

    /* Update cached well-known values */
    if (g_strcmp0(key, "history_size") == 0) {
        gint64 val;

        val = g_ascii_strtoll(value, NULL, 10);
        if (val > 0)
            priv->history_size = (guint)val;
    } else if (g_strcmp0(key, "prompt_format") == 0) {
        g_free(priv->prompt_format);
        priv->prompt_format = g_strdup(value);
    }
}

guint
bacon_config_get_history_size(BaconConfig *self)
{
    BaconConfigPrivate *priv;

    g_return_val_if_fail(BACON_IS_CONFIG(self), DEFAULT_HISTORY_SIZE);

    priv = bacon_config_get_instance_private(self);

    return priv->history_size;
}

const gchar *
bacon_config_get_prompt_format(BaconConfig *self)
{
    BaconConfigPrivate *priv;

    g_return_val_if_fail(BACON_IS_CONFIG(self), DEFAULT_PROMPT_FORMAT);

    priv = bacon_config_get_instance_private(self);

    return priv->prompt_format;
}

GPtrArray *
bacon_config_get_module_paths(BaconConfig *self)
{
    BaconConfigPrivate *priv;

    g_return_val_if_fail(BACON_IS_CONFIG(self), NULL);

    priv = bacon_config_get_instance_private(self);

    return priv->module_paths;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-config.c - Shell configuration management */

#define CRSH_COMPILATION
#include "crsh-config.h"
#include "../crsh-types.h"

#include <string.h>
#include <stdlib.h>

/**
 * SECTION:crsh-config
 * @title: CrshConfig
 * @short_description: Configuration management
 *
 * #CrshConfig loads and manages shell configuration from XDG-compliant
 * paths.  It provides a simple key-value store with typed accessors and
 * sensible defaults for all built-in settings.
 */

#define DEFAULT_HISTORY_SIZE 10000
#define DEFAULT_PROMPT_FORMAT "\\u@\\h:\\w\\$ "

typedef struct _CrshConfigPrivate CrshConfigPrivate;

struct _CrshConfigPrivate
{
    gchar       *config_dir;
    guint        history_size;
    gchar       *prompt_format;
    GPtrArray   *module_paths;   /* (element-type gchar*) */
    GHashTable  *settings;       /* gchar* -> gchar* */
};

struct _CrshConfig
{
    GObject parent_instance;
};

G_DEFINE_FINAL_TYPE_WITH_PRIVATE(CrshConfig, crsh_config, G_TYPE_OBJECT)

static void
crsh_config_finalize(GObject *object)
{
    CrshConfigPrivate *priv;

    priv = crsh_config_get_instance_private(CRSH_CONFIG(object));

    g_free(priv->config_dir);
    g_free(priv->prompt_format);
    g_ptr_array_unref(priv->module_paths);
    g_hash_table_destroy(priv->settings);

    G_OBJECT_CLASS(crsh_config_parent_class)->finalize(object);
}

static void
crsh_config_class_init(CrshConfigClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->finalize = crsh_config_finalize;
}

static void
crsh_config_init(CrshConfig *self)
{
    CrshConfigPrivate *priv;
    const gchar *xdg_config;

    priv = crsh_config_get_instance_private(self);

    /* Determine config directory */
    xdg_config = g_get_user_config_dir();
    priv->config_dir = g_build_filename(xdg_config, "crsh", NULL);

    /* Defaults */
    priv->history_size = DEFAULT_HISTORY_SIZE;
    priv->prompt_format = g_strdup(DEFAULT_PROMPT_FORMAT);

    priv->module_paths = g_ptr_array_new_with_free_func(g_free);

    /* Default module search paths */
#ifdef CRSH_MODULEDIR
    g_ptr_array_add(priv->module_paths, g_strdup(CRSH_MODULEDIR));
#endif

    {
        gchar *user_module_dir;

        user_module_dir = g_build_filename(g_get_home_dir(), ".crsh",
                                            "modules", NULL);
        g_ptr_array_add(priv->module_paths, user_module_dir);
    }

#ifdef CRSH_DEV_MODULE_DIR
    g_ptr_array_add(priv->module_paths, g_strdup(CRSH_DEV_MODULE_DIR));
#endif

    priv->settings = g_hash_table_new_full(g_str_hash, g_str_equal,
                                            g_free, g_free);
}

CrshConfig *
crsh_config_new(void)
{
    return g_object_new(CRSH_TYPE_CONFIG, NULL);
}

/**
 * parse_key_value_file:
 * @self: a #CrshConfig
 * @contents: file contents to parse
 *
 * Parses a simple KEY=VALUE configuration file.  Blank lines and
 * lines starting with '#' are ignored.  Values may be optionally
 * quoted with double quotes.
 */
static void
parse_key_value_file(CrshConfig *self, const gchar *contents)
{
    CrshConfigPrivate *priv;
    gchar **lines;
    gchar **p;

    priv = crsh_config_get_instance_private(self);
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
crsh_config_load(CrshConfig   *self,
                  const gchar  *path,
                  GError      **error)
{
    gchar *contents;

    g_return_val_if_fail(CRSH_IS_CONFIG(self), FALSE);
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
crsh_config_get_string(CrshConfig  *self,
                        const gchar *key)
{
    CrshConfigPrivate *priv;

    g_return_val_if_fail(CRSH_IS_CONFIG(self), NULL);
    g_return_val_if_fail(key != NULL, NULL);

    priv = crsh_config_get_instance_private(self);

    return g_hash_table_lookup(priv->settings, key);
}

gint
crsh_config_get_int(CrshConfig  *self,
                     const gchar *key)
{
    const gchar *val;

    val = crsh_config_get_string(self, key);
    if (val == NULL)
        return 0;

    return (gint)g_ascii_strtoll(val, NULL, 10);
}

gboolean
crsh_config_get_bool(CrshConfig  *self,
                      const gchar *key)
{
    const gchar *val;

    val = crsh_config_get_string(self, key);
    if (val == NULL)
        return FALSE;

    if (g_ascii_strcasecmp(val, "true") == 0 ||
        g_ascii_strcasecmp(val, "yes") == 0 ||
        g_ascii_strcasecmp(val, "1") == 0)
        return TRUE;

    return FALSE;
}

void
crsh_config_set(CrshConfig  *self,
                 const gchar *key,
                 const gchar *value)
{
    CrshConfigPrivate *priv;

    g_return_if_fail(CRSH_IS_CONFIG(self));
    g_return_if_fail(key != NULL);
    g_return_if_fail(value != NULL);

    priv = crsh_config_get_instance_private(self);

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
crsh_config_get_history_size(CrshConfig *self)
{
    CrshConfigPrivate *priv;

    g_return_val_if_fail(CRSH_IS_CONFIG(self), DEFAULT_HISTORY_SIZE);

    priv = crsh_config_get_instance_private(self);

    return priv->history_size;
}

const gchar *
crsh_config_get_prompt_format(CrshConfig *self)
{
    CrshConfigPrivate *priv;

    g_return_val_if_fail(CRSH_IS_CONFIG(self), DEFAULT_PROMPT_FORMAT);

    priv = crsh_config_get_instance_private(self);

    return priv->prompt_format;
}

GPtrArray *
crsh_config_get_module_paths(CrshConfig *self)
{
    CrshConfigPrivate *priv;

    g_return_val_if_fail(CRSH_IS_CONFIG(self), NULL);

    priv = crsh_config_get_instance_private(self);

    return priv->module_paths;
}

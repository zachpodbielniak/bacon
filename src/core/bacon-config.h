/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-config.h - Shell configuration management */

#ifndef BACON_CONFIG_H
#define BACON_CONFIG_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_CONFIG (bacon_config_get_type())

G_DECLARE_FINAL_TYPE(BaconConfig, bacon_config, BACON, CONFIG, GObject)

/**
 * bacon_config_new:
 *
 * Creates a new #BaconConfig with default values.  The configuration
 * directory defaults to $XDG_CONFIG_HOME/bacon (or ~/.config/bacon).
 *
 * Returns: (transfer full): a new #BaconConfig
 */
BaconConfig *bacon_config_new (void);

/**
 * bacon_config_load:
 * @self: a #BaconConfig
 * @path: path to a configuration file
 * @error: return location for a #GError, or %NULL
 *
 * Loads configuration from the file at @path.  Values in the file
 * override the defaults.  If the file does not exist, defaults are
 * kept and %TRUE is returned.
 *
 * Returns: %TRUE on success, %FALSE on parse error
 */
gboolean bacon_config_load (BaconConfig   *self,
                             const gchar  *path,
                             GError      **error);

/**
 * bacon_config_get_string:
 * @self: a #BaconConfig
 * @key: the configuration key
 *
 * Retrieves a string configuration value.
 *
 * Returns: (transfer none) (nullable): the value, or %NULL if unset
 */
const gchar *bacon_config_get_string (BaconConfig  *self,
                                      const gchar *key);

/**
 * bacon_config_get_int:
 * @self: a #BaconConfig
 * @key: the configuration key
 *
 * Retrieves an integer configuration value.
 *
 * Returns: the integer value, or 0 if unset or not an integer
 */
gint bacon_config_get_int (BaconConfig  *self,
                            const gchar *key);

/**
 * bacon_config_get_bool:
 * @self: a #BaconConfig
 * @key: the configuration key
 *
 * Retrieves a boolean configuration value.
 *
 * Returns: the boolean value, or %FALSE if unset
 */
gboolean bacon_config_get_bool (BaconConfig  *self,
                                 const gchar *key);

/**
 * bacon_config_set:
 * @self: a #BaconConfig
 * @key: the configuration key
 * @value: the value to set
 *
 * Sets a configuration value.  The value is stored as a string
 * and converted as needed by the typed getters.
 */
void bacon_config_set (BaconConfig  *self,
                        const gchar *key,
                        const gchar *value);

/**
 * bacon_config_get_history_size:
 * @self: a #BaconConfig
 *
 * Returns the configured maximum history size (default 10000).
 *
 * Returns: the history size limit
 */
guint bacon_config_get_history_size (BaconConfig *self);

/**
 * bacon_config_get_prompt_format:
 * @self: a #BaconConfig
 *
 * Returns the configured prompt format string.
 *
 * Returns: (transfer none): the prompt format (default "\\u@\\h:\\w\\$ ")
 */
const gchar *bacon_config_get_prompt_format (BaconConfig *self);

/**
 * bacon_config_get_module_paths:
 * @self: a #BaconConfig
 *
 * Returns the list of directories searched for loadable modules.
 *
 * Returns: (transfer none) (element-type utf8): a #GPtrArray of
 *     path strings
 */
GPtrArray *bacon_config_get_module_paths (BaconConfig *self);

G_END_DECLS

#endif /* BACON_CONFIG_H */

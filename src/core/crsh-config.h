/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-config.h - Shell configuration management */

#ifndef CRSH_CONFIG_H
#define CRSH_CONFIG_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_CONFIG (crsh_config_get_type())

G_DECLARE_FINAL_TYPE(CrshConfig, crsh_config, CRSH, CONFIG, GObject)

/**
 * crsh_config_new:
 *
 * Creates a new #CrshConfig with default values.  The configuration
 * directory defaults to $XDG_CONFIG_HOME/crsh (or ~/.config/crsh).
 *
 * Returns: (transfer full): a new #CrshConfig
 */
CrshConfig *crsh_config_new (void);

/**
 * crsh_config_load:
 * @self: a #CrshConfig
 * @path: path to a configuration file
 * @error: return location for a #GError, or %NULL
 *
 * Loads configuration from the file at @path.  Values in the file
 * override the defaults.  If the file does not exist, defaults are
 * kept and %TRUE is returned.
 *
 * Returns: %TRUE on success, %FALSE on parse error
 */
gboolean crsh_config_load (CrshConfig   *self,
                             const gchar  *path,
                             GError      **error);

/**
 * crsh_config_get_string:
 * @self: a #CrshConfig
 * @key: the configuration key
 *
 * Retrieves a string configuration value.
 *
 * Returns: (transfer none) (nullable): the value, or %NULL if unset
 */
const gchar *crsh_config_get_string (CrshConfig  *self,
                                      const gchar *key);

/**
 * crsh_config_get_int:
 * @self: a #CrshConfig
 * @key: the configuration key
 *
 * Retrieves an integer configuration value.
 *
 * Returns: the integer value, or 0 if unset or not an integer
 */
gint crsh_config_get_int (CrshConfig  *self,
                            const gchar *key);

/**
 * crsh_config_get_bool:
 * @self: a #CrshConfig
 * @key: the configuration key
 *
 * Retrieves a boolean configuration value.
 *
 * Returns: the boolean value, or %FALSE if unset
 */
gboolean crsh_config_get_bool (CrshConfig  *self,
                                 const gchar *key);

/**
 * crsh_config_set:
 * @self: a #CrshConfig
 * @key: the configuration key
 * @value: the value to set
 *
 * Sets a configuration value.  The value is stored as a string
 * and converted as needed by the typed getters.
 */
void crsh_config_set (CrshConfig  *self,
                        const gchar *key,
                        const gchar *value);

/**
 * crsh_config_get_history_size:
 * @self: a #CrshConfig
 *
 * Returns the configured maximum history size (default 10000).
 *
 * Returns: the history size limit
 */
guint crsh_config_get_history_size (CrshConfig *self);

/**
 * crsh_config_get_prompt_format:
 * @self: a #CrshConfig
 *
 * Returns the configured prompt format string.
 *
 * Returns: (transfer none): the prompt format (default "\\u@\\h:\\w\\$ ")
 */
const gchar *crsh_config_get_prompt_format (CrshConfig *self);

/**
 * crsh_config_get_module_paths:
 * @self: a #CrshConfig
 *
 * Returns the list of directories searched for loadable modules.
 *
 * Returns: (transfer none) (element-type utf8): a #GPtrArray of
 *     path strings
 */
GPtrArray *crsh_config_get_module_paths (CrshConfig *self);

G_END_DECLS

#endif /* CRSH_CONFIG_H */

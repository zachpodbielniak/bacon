/*
 * crsh-version.h.in - CRSH Version Information Template
 *
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This file is processed by the build system to generate crsh-version.h
 */

#ifndef CRSH_VERSION_H
#define CRSH_VERSION_H

#include <glib.h>

G_BEGIN_DECLS

/**
 * CRSH_VERSION_MAJOR:
 *
 * The major version component of the CRSH library.
 */
#ifndef CRSH_VERSION_MAJOR
#define CRSH_VERSION_MAJOR (0)
#endif

/**
 * CRSH_VERSION_MINOR:
 *
 * The minor version component of the CRSH library.
 */
#ifndef CRSH_VERSION_MINOR
#define CRSH_VERSION_MINOR (1)
#endif

/**
 * CRSH_VERSION_MICRO:
 *
 * The micro version component of the CRSH library.
 */
#ifndef CRSH_VERSION_MICRO
#define CRSH_VERSION_MICRO (0)
#endif

/**
 * CRSH_VERSION_STRING:
 *
 * The full version string of the CRSH library.
 */
#define CRSH_VERSION_STRING "0.1.0"

/**
 * CRSH_CHECK_VERSION:
 * @major: the major version to check for
 * @minor: the minor version to check for
 * @micro: the micro version to check for
 *
 * Checks whether the CRSH library version is at least the
 * requested version.
 *
 * Returns: %TRUE if the version is satisfied
 */
#define CRSH_CHECK_VERSION(major, minor, micro) \
    ((CRSH_VERSION_MAJOR > (major)) || \
     (CRSH_VERSION_MAJOR == (major) && CRSH_VERSION_MINOR > (minor)) || \
     (CRSH_VERSION_MAJOR == (major) && CRSH_VERSION_MINOR == (minor) && \
      CRSH_VERSION_MICRO >= (micro)))

/**
 * crsh_get_version:
 * @major: (out) (optional): location for major version
 * @minor: (out) (optional): location for minor version
 * @micro: (out) (optional): location for micro version
 *
 * Retrieves the runtime version of the CRSH library.
 */
void crsh_get_version (guint *major, guint *minor, guint *micro);

/**
 * crsh_get_version_string:
 *
 * Retrieves the runtime version string of the CRSH library.
 *
 * Returns: (transfer none): the version string
 */
const gchar *crsh_get_version_string (void);

G_END_DECLS

#endif /* CRSH_VERSION_H */

/*
 * bacon-version.h.in - BACON Version Information Template
 *
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This file is processed by the build system to generate bacon-version.h
 */

#ifndef BACON_VERSION_H
#define BACON_VERSION_H

#include <glib.h>

G_BEGIN_DECLS

/**
 * BACON_VERSION_MAJOR:
 *
 * The major version component of the BACON library.
 */
#ifndef BACON_VERSION_MAJOR
#define BACON_VERSION_MAJOR (0)
#endif

/**
 * BACON_VERSION_MINOR:
 *
 * The minor version component of the BACON library.
 */
#ifndef BACON_VERSION_MINOR
#define BACON_VERSION_MINOR (1)
#endif

/**
 * BACON_VERSION_MICRO:
 *
 * The micro version component of the BACON library.
 */
#ifndef BACON_VERSION_MICRO
#define BACON_VERSION_MICRO (0)
#endif

/**
 * BACON_VERSION_STRING:
 *
 * The full version string of the BACON library.
 */
#define BACON_VERSION_STRING "0.1.0"

/**
 * BACON_CHECK_VERSION:
 * @major: the major version to check for
 * @minor: the minor version to check for
 * @micro: the micro version to check for
 *
 * Checks whether the BACON library version is at least the
 * requested version.
 *
 * Returns: %TRUE if the version is satisfied
 */
#define BACON_CHECK_VERSION(major, minor, micro) \
    ((BACON_VERSION_MAJOR > (major)) || \
     (BACON_VERSION_MAJOR == (major) && BACON_VERSION_MINOR > (minor)) || \
     (BACON_VERSION_MAJOR == (major) && BACON_VERSION_MINOR == (minor) && \
      BACON_VERSION_MICRO >= (micro)))

/**
 * bacon_get_version:
 * @major: (out) (optional): location for major version
 * @minor: (out) (optional): location for minor version
 * @micro: (out) (optional): location for micro version
 *
 * Retrieves the runtime version of the BACON library.
 */
void bacon_get_version (guint *major, guint *minor, guint *micro);

/**
 * bacon_get_version_string:
 *
 * Retrieves the runtime version string of the BACON library.
 *
 * Returns: (transfer none): the version string
 */
const gchar *bacon_get_version_string (void);

G_END_DECLS

#endif /* BACON_VERSION_H */

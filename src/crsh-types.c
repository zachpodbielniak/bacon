/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-types.c - Error quark implementation */

#define CRSH_COMPILATION
#include "crsh-types.h"

/**
 * crsh_error_quark:
 *
 * Returns the #GQuark for the %CRSH_ERROR domain.
 *
 * Returns: the error quark
 */
GQuark
crsh_error_quark(void)
{
    return g_quark_from_static_string("crsh-error-quark");
}

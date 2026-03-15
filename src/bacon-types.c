/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-types.c - Error quark implementation */

#define BACON_COMPILATION
#include "bacon-types.h"

/**
 * bacon_error_quark:
 *
 * Returns the #GQuark for the %BACON_ERROR domain.
 *
 * Returns: the error quark
 */
GQuark
bacon_error_quark(void)
{
    return g_quark_from_static_string("bacon-error-quark");
}

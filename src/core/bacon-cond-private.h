/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_COND_PRIVATE_H
#define BACON_COND_PRIVATE_H

#include "bacon-parser.h"
#include "bacon-environment.h"

G_BEGIN_DECLS

G_GNUC_INTERNAL gint bacon_cond_evaluate (BaconParser      *parser,
                                          BaconEnvironment *env,
                                          const gchar      *expression);

G_END_DECLS

#endif /* BACON_COND_PRIVATE_H */

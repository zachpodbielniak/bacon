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

G_GNUC_INTERNAL gchar *bacon_cond_expand (BaconParser      *parser,
                                          BaconEnvironment *env,
                                          const gchar      *source,
                                          gboolean          pattern);

G_GNUC_INTERNAL gboolean bacon_cond_is_set (BaconEnvironment *env,
                                            const gchar      *name);

G_GNUC_INTERNAL gboolean bacon_cond_test_unary (BaconEnvironment *env,
                                                gchar             op,
                                                const gchar      *operand);

G_END_DECLS

#endif /* BACON_COND_PRIVATE_H */

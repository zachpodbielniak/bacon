/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-test-command.h - test/[ builtin command */

#ifndef BACON_TEST_COMMAND_H
#define BACON_TEST_COMMAND_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include "bacon-command.h"

G_BEGIN_DECLS

#define BACON_TYPE_TEST_COMMAND (bacon_test_command_get_type())

G_DECLARE_FINAL_TYPE(BaconTestCommand, bacon_test_command, BACON, TEST_COMMAND, BaconCommand)

BaconTestCommand *bacon_test_command_new (void);

G_END_DECLS

#endif /* BACON_TEST_COMMAND_H */

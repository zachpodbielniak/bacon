/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon.h - Umbrella header for Bacon (Bourne-Ascended C Orchestration in a Nutshell) */

#ifndef BACON_H
#define BACON_H

/**
 * SECTION:bacon
 * @title: Bacon
 * @short_description: GLib/GObject-native login shell
 *
 * Bacon (Bourne-Ascended C Orchestration in a Nutshell) is a modular, GObject-based login shell
 * with Crispy script integration and a rich plugin architecture.
 *
 * To use the library, include only this header:
 * |[<!-- language="C" -->
 * #include <bacon.h>
 * ]|
 */

#define BACON_INSIDE

/* Common types and enumerations */
#include "bacon-types.h"
#include "bacon-enums.h"
#include "bacon-version.h"

/* Interfaces */
#include "interfaces/bacon-executable.h"
#include "interfaces/bacon-input-filter.h"
#include "interfaces/bacon-command-interceptor.h"
#include "interfaces/bacon-output-filter.h"
#include "interfaces/bacon-prompt-provider.h"
#include "interfaces/bacon-completion-provider.h"
#include "interfaces/bacon-directory-hook.h"
#include "interfaces/bacon-variable-hook.h"
#include "interfaces/bacon-job-hook.h"
#include "interfaces/bacon-error-handler.h"
#include "interfaces/bacon-pipeline-observer.h"
#include "interfaces/bacon-signal-handler.h"
#include "interfaces/bacon-startup-shutdown.h"

/* Module system */
#include "module/bacon-module.h"
#include "module/bacon-module-manager.h"
#include "module/bacon-module-info.h"

/* Core types */
#include "core/bacon-shell.h"
#include "core/bacon-builtins.h"
#include "core/bacon-parser.h"
#include "core/bacon-pipeline.h"
#include "core/bacon-pipeline-stage.h"
#include "core/bacon-environment.h"
#include "core/bacon-history.h"
#include "core/bacon-job-manager.h"
#include "core/bacon-config.h"
#include "core/bacon-io-context.h"
#include "core/bacon-glob.h"

/* Commands */
#include "commands/bacon-command.h"

/* Executable implementations */
#include "executables/bacon-external-command.h"
#include "executables/bacon-crispy-command.h"
#include "executables/bacon-bash-eval.h"
#include "executables/bacon-alias-exec.h"

/* Boxed types */
#include "boxed/bacon-token.h"
#include "boxed/bacon-redirection.h"
#include "boxed/bacon-completion.h"
#include "boxed/bacon-pipeline-result.h"
#include "boxed/bacon-bash-result.h"
#include "boxed/bacon-structured-data.h"

#undef BACON_INSIDE

#endif /* BACON_H */

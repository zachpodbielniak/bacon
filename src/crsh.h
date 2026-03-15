/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh.h - Umbrella header for Crsh (Crispy Shell) */

#ifndef CRSH_H
#define CRSH_H

/**
 * SECTION:crsh
 * @title: Crsh
 * @short_description: GLib/GObject-native login shell
 *
 * Crsh (Crispy Shell) is a modular, GObject-based login shell
 * with Crispy script integration and a rich plugin architecture.
 *
 * To use the library, include only this header:
 * |[<!-- language="C" -->
 * #include <crsh.h>
 * ]|
 */

#define CRSH_INSIDE

/* Common types and enumerations */
#include "crsh-types.h"
#include "crsh-enums.h"
#include "crsh-version.h"

/* Interfaces */
#include "interfaces/crsh-executable.h"
#include "interfaces/crsh-input-filter.h"
#include "interfaces/crsh-command-interceptor.h"
#include "interfaces/crsh-output-filter.h"
#include "interfaces/crsh-prompt-provider.h"
#include "interfaces/crsh-completion-provider.h"
#include "interfaces/crsh-directory-hook.h"
#include "interfaces/crsh-variable-hook.h"
#include "interfaces/crsh-job-hook.h"
#include "interfaces/crsh-error-handler.h"
#include "interfaces/crsh-pipeline-observer.h"
#include "interfaces/crsh-signal-handler.h"
#include "interfaces/crsh-startup-shutdown.h"

/* Module system */
#include "module/crsh-module.h"
#include "module/crsh-module-manager.h"
#include "module/crsh-module-info.h"

/* Core types */
#include "core/crsh-shell.h"
#include "core/crsh-parser.h"
#include "core/crsh-pipeline.h"
#include "core/crsh-pipeline-stage.h"
#include "core/crsh-environment.h"
#include "core/crsh-history.h"
#include "core/crsh-job-manager.h"
#include "core/crsh-config.h"
#include "core/crsh-io-context.h"
#include "core/crsh-glob.h"

/* Commands */
#include "commands/crsh-command.h"

/* Executable implementations */
#include "executables/crsh-external-command.h"
#include "executables/crsh-crispy-command.h"
#include "executables/crsh-bash-eval.h"
#include "executables/crsh-alias-exec.h"

/* Boxed types */
#include "boxed/crsh-token.h"
#include "boxed/crsh-redirection.h"
#include "boxed/crsh-completion.h"
#include "boxed/crsh-pipeline-result.h"
#include "boxed/crsh-bash-result.h"

#undef CRSH_INSIDE

#endif /* CRSH_H */

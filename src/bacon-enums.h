/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-enums.h - Hook points and module priorities */

#ifndef BACON_ENUMS_H
#define BACON_ENUMS_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib.h>

G_BEGIN_DECLS

/**
 * BaconHookPoint:
 * @BACON_HOOK_INPUT_FILTER: Pre-parse input text transformation.
 * @BACON_HOOK_INPUT_RECEIVED: Raw input line received from user.
 * @BACON_HOOK_COMMAND_INTERCEPTOR: Post-parse command interception.
 * @BACON_HOOK_PRE_PARSE: Before parsing the input into an AST.
 * @BACON_HOOK_POST_PARSE: After parsing, before execution planning.
 * @BACON_HOOK_PRE_EXECUTE: Before executing a command or pipeline.
 * @BACON_HOOK_POST_EXECUTE: After execution completes.
 * @BACON_HOOK_OUTPUT_FILTER: Output text transformation.
 * @BACON_HOOK_PROMPT: Prompt segment generation.
 * @BACON_HOOK_PROMPT_RENDER: When the prompt is about to be rendered.
 * @BACON_HOOK_COMPLETION: Tab-completion candidate generation.
 * @BACON_HOOK_COMPLETION_REQUEST: Tab completion requested.
 * @BACON_HOOK_DIRECTORY_CHANGED: Working directory has changed.
 * @BACON_HOOK_VARIABLE_CHANGED: A shell variable was set or unset.
 * @BACON_HOOK_JOB_STARTED: A background job was started.
 * @BACON_HOOK_JOB_FINISHED: A background job completed.
 * @BACON_HOOK_JOB_STOPPED: A job was suspended (SIGTSTP).
 * @BACON_HOOK_ERROR: An error occurred during processing.
 * @BACON_HOOK_PIPELINE_STAGE: Pipeline stage start/complete notification.
 * @BACON_HOOK_SIGNAL: A signal was received by the shell.
 * @BACON_HOOK_STARTUP: Shell is starting up.
 * @BACON_HOOK_SHUTDOWN: Shell is shutting down.
 * @BACON_HOOK_LINE_ACCEPTED: A complete line was accepted for processing.
 * @BACON_HOOK_ALIAS_EXPANDED: An alias was expanded.
 * @BACON_HOOK_GLOB_EXPANDED: A glob pattern was expanded.
 * @BACON_HOOK_LAST: Sentinel value; not a valid hook point.
 *
 * Points in the shell lifecycle where modules can intercept processing.
 * This enum also serves as the hook type index used by the module manager
 * for dispatch (formerly BaconHookType).
 */
typedef enum
{
    BACON_HOOK_INPUT_FILTER = 0,
    BACON_HOOK_INPUT_RECEIVED = BACON_HOOK_INPUT_FILTER,
    BACON_HOOK_COMMAND_INTERCEPTOR,
    BACON_HOOK_PRE_PARSE = BACON_HOOK_COMMAND_INTERCEPTOR,
    BACON_HOOK_POST_PARSE,
    BACON_HOOK_PRE_EXECUTE,
    BACON_HOOK_POST_EXECUTE,
    BACON_HOOK_OUTPUT_FILTER,
    BACON_HOOK_PROMPT,
    BACON_HOOK_PROMPT_RENDER = BACON_HOOK_PROMPT,
    BACON_HOOK_COMPLETION,
    BACON_HOOK_COMPLETION_REQUEST = BACON_HOOK_COMPLETION,
    BACON_HOOK_DIRECTORY_CHANGED,
    BACON_HOOK_VARIABLE_CHANGED,
    BACON_HOOK_JOB_STARTED,
    BACON_HOOK_JOB_FINISHED,
    BACON_HOOK_JOB_STOPPED,
    BACON_HOOK_ERROR,
    BACON_HOOK_PIPELINE_STAGE,
    BACON_HOOK_SIGNAL,
    BACON_HOOK_STARTUP,
    BACON_HOOK_SHUTDOWN,
    BACON_HOOK_LINE_ACCEPTED,
    BACON_HOOK_ALIAS_EXPANDED,
    BACON_HOOK_GLOB_EXPANDED,
    BACON_HOOK_LAST
} BaconHookPoint;

/**
 * BaconHookType:
 *
 * Backward-compatible alias for #BaconHookPoint.
 */
typedef BaconHookPoint BaconHookType;

/**
 * BaconModulePriority:
 * @BACON_MODULE_PRIORITY_FIRST: Alias for HIGHEST (-1000).
 * @BACON_MODULE_PRIORITY_HIGHEST: Runs first (-1000).
 * @BACON_MODULE_PRIORITY_HIGH: Higher than normal (-100).
 * @BACON_MODULE_PRIORITY_NORMAL: Default priority (0).
 * @BACON_MODULE_PRIORITY_LOW: Lower than normal (100).
 * @BACON_MODULE_PRIORITY_LOWEST: Runs last (1000).
 * @BACON_MODULE_PRIORITY_LAST: Alias for LOWEST (1000).
 *
 * Priority values controlling the order in which modules are invoked
 * at each hook point. Lower values run first.
 */
typedef enum
{
    BACON_MODULE_PRIORITY_FIRST   = -1000,
    BACON_MODULE_PRIORITY_HIGHEST = -1000,
    BACON_MODULE_PRIORITY_HIGH    = -100,
    BACON_MODULE_PRIORITY_NORMAL  = 0,
    BACON_MODULE_PRIORITY_LOW     = 100,
    BACON_MODULE_PRIORITY_LOWEST  = 1000,
    BACON_MODULE_PRIORITY_LAST    = 1000
} BaconModulePriority;

/**
 * BaconModuleState:
 * @BACON_MODULE_INACTIVE: Module is loaded but not active.
 * @BACON_MODULE_ACTIVE: Module is active and receiving hooks.
 * @BACON_MODULE_ERROR: Module encountered an error and was deactivated.
 *
 * Runtime state of a loaded module.
 */
typedef enum
{
    BACON_MODULE_INACTIVE,
    BACON_MODULE_ACTIVE,
    BACON_MODULE_ERROR
} BaconModuleState;

G_END_DECLS

#endif /* BACON_ENUMS_H */

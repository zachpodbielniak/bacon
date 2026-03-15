/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-enums.h - Hook points and module priorities */

#ifndef CRSH_ENUMS_H
#define CRSH_ENUMS_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib.h>

G_BEGIN_DECLS

/**
 * CrshHookPoint:
 * @CRSH_HOOK_INPUT_RECEIVED: Raw input line received from user.
 * @CRSH_HOOK_PRE_PARSE: Before parsing the input into an AST.
 * @CRSH_HOOK_POST_PARSE: After parsing, before execution planning.
 * @CRSH_HOOK_PRE_EXECUTE: Before executing a command or pipeline.
 * @CRSH_HOOK_POST_EXECUTE: After execution completes.
 * @CRSH_HOOK_PROMPT_RENDER: When the prompt is about to be rendered.
 * @CRSH_HOOK_COMPLETION_REQUEST: Tab completion requested.
 * @CRSH_HOOK_DIRECTORY_CHANGED: Working directory has changed.
 * @CRSH_HOOK_VARIABLE_CHANGED: A shell variable was set or unset.
 * @CRSH_HOOK_JOB_STARTED: A background job was started.
 * @CRSH_HOOK_JOB_FINISHED: A background job completed.
 * @CRSH_HOOK_JOB_STOPPED: A job was suspended (SIGTSTP).
 * @CRSH_HOOK_ERROR: An error occurred during processing.
 * @CRSH_HOOK_SIGNAL: A signal was received by the shell.
 * @CRSH_HOOK_STARTUP: Shell is starting up.
 * @CRSH_HOOK_SHUTDOWN: Shell is shutting down.
 * @CRSH_HOOK_LINE_ACCEPTED: A complete line was accepted for processing.
 * @CRSH_HOOK_ALIAS_EXPANDED: An alias was expanded.
 * @CRSH_HOOK_GLOB_EXPANDED: A glob pattern was expanded.
 * @CRSH_HOOK_LAST: Sentinel value; not a valid hook point.
 *
 * Points in the shell lifecycle where modules can intercept processing.
 */
typedef enum
{
    CRSH_HOOK_INPUT_RECEIVED,
    CRSH_HOOK_PRE_PARSE,
    CRSH_HOOK_POST_PARSE,
    CRSH_HOOK_PRE_EXECUTE,
    CRSH_HOOK_POST_EXECUTE,
    CRSH_HOOK_PROMPT_RENDER,
    CRSH_HOOK_COMPLETION_REQUEST,
    CRSH_HOOK_DIRECTORY_CHANGED,
    CRSH_HOOK_VARIABLE_CHANGED,
    CRSH_HOOK_JOB_STARTED,
    CRSH_HOOK_JOB_FINISHED,
    CRSH_HOOK_JOB_STOPPED,
    CRSH_HOOK_ERROR,
    CRSH_HOOK_SIGNAL,
    CRSH_HOOK_STARTUP,
    CRSH_HOOK_SHUTDOWN,
    CRSH_HOOK_LINE_ACCEPTED,
    CRSH_HOOK_ALIAS_EXPANDED,
    CRSH_HOOK_GLOB_EXPANDED,
    CRSH_HOOK_LAST
} CrshHookPoint;

/**
 * CrshModulePriority:
 * @CRSH_MODULE_PRIORITY_HIGHEST: Runs first (-1000).
 * @CRSH_MODULE_PRIORITY_HIGH: Higher than normal (-100).
 * @CRSH_MODULE_PRIORITY_NORMAL: Default priority (0).
 * @CRSH_MODULE_PRIORITY_LOW: Lower than normal (100).
 * @CRSH_MODULE_PRIORITY_LOWEST: Runs last (1000).
 *
 * Priority values controlling the order in which modules are invoked
 * at each hook point. Lower values run first.
 */
typedef enum
{
    CRSH_MODULE_PRIORITY_HIGHEST = -1000,
    CRSH_MODULE_PRIORITY_HIGH    = -100,
    CRSH_MODULE_PRIORITY_NORMAL  = 0,
    CRSH_MODULE_PRIORITY_LOW     = 100,
    CRSH_MODULE_PRIORITY_LOWEST  = 1000
} CrshModulePriority;

/**
 * CrshModuleState:
 * @CRSH_MODULE_INACTIVE: Module is loaded but not active.
 * @CRSH_MODULE_ACTIVE: Module is active and receiving hooks.
 * @CRSH_MODULE_ERROR: Module encountered an error and was deactivated.
 *
 * Runtime state of a loaded module.
 */
typedef enum
{
    CRSH_MODULE_INACTIVE,
    CRSH_MODULE_ACTIVE,
    CRSH_MODULE_ERROR
} CrshModuleState;

G_END_DECLS

#endif /* CRSH_ENUMS_H */

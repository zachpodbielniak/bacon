/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-types.h - Forward declarations and common types for Crsh */

#ifndef CRSH_TYPES_H
#define CRSH_TYPES_H

#include <glib.h>
#include <glib-object.h>

G_BEGIN_DECLS

/* ---- Interface forward declarations ---- */

typedef struct _CrshExecutable              CrshExecutable;
typedef struct _CrshExecutableInterface     CrshExecutableInterface;

typedef struct _CrshInputFilter             CrshInputFilter;
typedef struct _CrshInputFilterInterface    CrshInputFilterInterface;

typedef struct _CrshCommandInterceptor          CrshCommandInterceptor;
typedef struct _CrshCommandInterceptorInterface CrshCommandInterceptorInterface;

typedef struct _CrshOutputFilter             CrshOutputFilter;
typedef struct _CrshOutputFilterInterface    CrshOutputFilterInterface;

typedef struct _CrshPromptProvider           CrshPromptProvider;
typedef struct _CrshPromptProviderInterface  CrshPromptProviderInterface;

typedef struct _CrshCompletionProvider          CrshCompletionProvider;
typedef struct _CrshCompletionProviderInterface CrshCompletionProviderInterface;

typedef struct _CrshDirectoryHook           CrshDirectoryHook;
typedef struct _CrshDirectoryHookInterface  CrshDirectoryHookInterface;

typedef struct _CrshVariableHook            CrshVariableHook;
typedef struct _CrshVariableHookInterface   CrshVariableHookInterface;

typedef struct _CrshJobHook                 CrshJobHook;
typedef struct _CrshJobHookInterface        CrshJobHookInterface;

typedef struct _CrshErrorHandler            CrshErrorHandler;
typedef struct _CrshErrorHandlerInterface   CrshErrorHandlerInterface;

typedef struct _CrshPipelineObserver          CrshPipelineObserver;
typedef struct _CrshPipelineObserverInterface CrshPipelineObserverInterface;

typedef struct _CrshSignalHandler           CrshSignalHandler;
typedef struct _CrshSignalHandlerInterface  CrshSignalHandlerInterface;

typedef struct _CrshStartupShutdown          CrshStartupShutdown;
typedef struct _CrshStartupShutdownInterface CrshStartupShutdownInterface;

/* ---- Module forward declarations (derivable) ---- */

typedef struct _CrshModule          CrshModule;
typedef struct _CrshModuleClass     CrshModuleClass;

/* ---- Final type forward declarations ---- */

typedef struct _CrshModuleManager   CrshModuleManager;
typedef struct _CrshModuleInfo      CrshModuleInfo;
typedef struct _CrshShell           CrshShell;
typedef struct _CrshParser          CrshParser;
typedef struct _CrshPipeline        CrshPipeline;
typedef struct _CrshPipelineStage   CrshPipelineStage;
typedef struct _CrshEnvironment     CrshEnvironment;
typedef struct _CrshHistory         CrshHistory;
typedef struct _CrshJobManager      CrshJobManager;
typedef struct _CrshConfig          CrshConfig;
typedef struct _CrshIoContext       CrshIoContext;
typedef struct _CrshGlob            CrshGlob;
typedef struct _CrshCommand         CrshCommand;
typedef struct _CrshExternalCommand CrshExternalCommand;
typedef struct _CrshCrispyCommand   CrshCrispyCommand;
typedef struct _CrshBashEval        CrshBashEval;
typedef struct _CrshAliasExec       CrshAliasExec;

/* ---- Boxed type forward declarations ---- */

typedef struct _CrshToken           CrshToken;
typedef struct _CrshRedirection     CrshRedirection;
typedef struct _CrshCompletion      CrshCompletion;
typedef struct _CrshPipelineResult  CrshPipelineResult;
typedef struct _CrshBashResult      CrshBashResult;

/* ---- CrshFlags ---- */

/**
 * CrshFlags:
 * @CRSH_FLAG_NONE: No special flags.
 * @CRSH_FLAG_LOGIN: Shell is a login shell.
 * @CRSH_FLAG_INTERACTIVE: Shell is interactive.
 * @CRSH_FLAG_POSIX: Strict POSIX compliance mode.
 * @CRSH_FLAG_RESTRICTED: Restricted shell mode.
 * @CRSH_FLAG_VERBOSE: Print commands before execution.
 * @CRSH_FLAG_XTRACE: Print expanded commands (set -x).
 * @CRSH_FLAG_ERREXIT: Exit on first error (set -e).
 * @CRSH_FLAG_NOUNSET: Error on unset variables (set -u).
 * @CRSH_FLAG_PIPEFAIL: Pipeline fails if any stage fails.
 * @CRSH_FLAG_NOEXEC: Read but do not execute commands (set -n).
 *
 * Flags controlling shell behavior.
 */
typedef enum
{
    CRSH_FLAG_NONE        = 0,
    CRSH_FLAG_LOGIN       = 1 << 0,
    CRSH_FLAG_INTERACTIVE = 1 << 1,
    CRSH_FLAG_POSIX       = 1 << 2,
    CRSH_FLAG_RESTRICTED  = 1 << 3,
    CRSH_FLAG_VERBOSE     = 1 << 4,
    CRSH_FLAG_XTRACE      = 1 << 5,
    CRSH_FLAG_ERREXIT     = 1 << 6,
    CRSH_FLAG_NOUNSET     = 1 << 7,
    CRSH_FLAG_PIPEFAIL    = 1 << 8,
    CRSH_FLAG_NOEXEC      = 1 << 9
} CrshFlags;

/* ---- CrshExitCode ---- */

/**
 * CrshExitCode:
 * @CRSH_EXIT_SUCCESS: Successful execution.
 * @CRSH_EXIT_FAILURE: General failure.
 * @CRSH_EXIT_MISUSE: Misuse of shell command.
 * @CRSH_EXIT_CANNOT_EXEC: Command found but not executable.
 * @CRSH_EXIT_NOT_FOUND: Command not found.
 * @CRSH_EXIT_SIGNAL_BASE: Base value for signal exits (128 + signal).
 *
 * Standard exit codes for shell commands.
 */
typedef enum
{
    CRSH_EXIT_SUCCESS     = 0,
    CRSH_EXIT_FAILURE     = 1,
    CRSH_EXIT_MISUSE      = 2,
    CRSH_EXIT_CANNOT_EXEC = 126,
    CRSH_EXIT_NOT_FOUND   = 127,
    CRSH_EXIT_SIGNAL_BASE = 128
} CrshExitCode;

/* ---- CrshError ---- */

/**
 * CRSH_ERROR:
 *
 * Error domain for crsh operations.
 */
#define CRSH_ERROR (crsh_error_quark())

GQuark crsh_error_quark (void);

/**
 * CrshError:
 * @CRSH_ERROR_PARSE: Command parsing failed.
 * @CRSH_ERROR_EXEC: Command execution failed.
 * @CRSH_ERROR_IO: I/O error (redirection, pipe, etc.).
 * @CRSH_ERROR_NOT_FOUND: Command or file not found.
 * @CRSH_ERROR_COMPILE: Crispy script compilation failed.
 * @CRSH_ERROR_PERMISSION: Permission denied.
 * @CRSH_ERROR_PIPE: Pipe creation or operation failed.
 * @CRSH_ERROR_GLOB: Glob expansion failed.
 * @CRSH_ERROR_CONFIG: Configuration error.
 *
 * Error codes for the %CRSH_ERROR domain.
 */
typedef enum
{
    CRSH_ERROR_PARSE,
    CRSH_ERROR_EXEC,
    CRSH_ERROR_IO,
    CRSH_ERROR_NOT_FOUND,
    CRSH_ERROR_COMPILE,
    CRSH_ERROR_PERMISSION,
    CRSH_ERROR_PIPE,
    CRSH_ERROR_GLOB,
    CRSH_ERROR_CONFIG
} CrshError;

/* ---- CrshTokenType ---- */

/**
 * CrshTokenType:
 * @CRSH_TOKEN_WORD: A word (command, argument, variable expansion, etc.).
 * @CRSH_TOKEN_PIPE: Pipe operator (|).
 * @CRSH_TOKEN_AND: Logical AND (&&).
 * @CRSH_TOKEN_OR: Logical OR (||).
 * @CRSH_TOKEN_SEMICOLON: Command separator (;).
 * @CRSH_TOKEN_AMPERSAND: Background operator (&).
 * @CRSH_TOKEN_REDIRECT_IN: Input redirection (<).
 * @CRSH_TOKEN_REDIRECT_OUT: Output redirection (>).
 * @CRSH_TOKEN_REDIRECT_APPEND: Append redirection (>>).
 * @CRSH_TOKEN_REDIRECT_ERR: Stderr redirection (2>).
 * @CRSH_TOKEN_HEREDOC: Here-document (<<).
 * @CRSH_TOKEN_LPAREN: Left parenthesis (().
 * @CRSH_TOKEN_RPAREN: Right parenthesis ()).
 * @CRSH_TOKEN_NEWLINE: Newline separator.
 * @CRSH_TOKEN_EOF: End of input.
 *
 * Token types produced by the lexer.
 */
typedef enum
{
    CRSH_TOKEN_WORD,
    CRSH_TOKEN_PIPE,
    CRSH_TOKEN_AND,
    CRSH_TOKEN_OR,
    CRSH_TOKEN_SEMICOLON,
    CRSH_TOKEN_AMPERSAND,
    CRSH_TOKEN_REDIRECT_IN,
    CRSH_TOKEN_REDIRECT_OUT,
    CRSH_TOKEN_REDIRECT_APPEND,
    CRSH_TOKEN_REDIRECT_ERR,
    CRSH_TOKEN_HEREDOC,
    CRSH_TOKEN_LPAREN,
    CRSH_TOKEN_RPAREN,
    CRSH_TOKEN_NEWLINE,
    CRSH_TOKEN_EOF
} CrshTokenType;

/* ---- CrshRedirectionMode ---- */

/**
 * CrshRedirectionMode:
 * @CRSH_REDIR_INPUT: Input redirection (<).
 * @CRSH_REDIR_OUTPUT: Output redirection (>).
 * @CRSH_REDIR_APPEND: Append output (>>).
 * @CRSH_REDIR_ERR_OUTPUT: Stderr redirection (2>).
 * @CRSH_REDIR_ERR_APPEND: Stderr append (2>>).
 * @CRSH_REDIR_HEREDOC: Here-document (<<).
 * @CRSH_REDIR_HERESTRING: Here-string (<<<).
 *
 * Modes for I/O redirections.
 */
typedef enum
{
    CRSH_REDIR_INPUT,
    CRSH_REDIR_OUTPUT,
    CRSH_REDIR_APPEND,
    CRSH_REDIR_ERR_OUTPUT,
    CRSH_REDIR_ERR_APPEND,
    CRSH_REDIR_HEREDOC,
    CRSH_REDIR_HERESTRING
} CrshRedirectionMode;

G_END_DECLS

#endif /* CRSH_TYPES_H */

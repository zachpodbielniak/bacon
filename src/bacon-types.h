/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-types.h - Forward declarations and common types for Bacon */

#ifndef BACON_TYPES_H
#define BACON_TYPES_H

#include <glib.h>
#include <glib-object.h>

G_BEGIN_DECLS

/* ---- Interface forward declarations ---- */

typedef struct _BaconExecutable              BaconExecutable;
typedef struct _BaconExecutableInterface     BaconExecutableInterface;

typedef struct _BaconInputFilter             BaconInputFilter;
typedef struct _BaconInputFilterInterface    BaconInputFilterInterface;

typedef struct _BaconCommandInterceptor          BaconCommandInterceptor;
typedef struct _BaconCommandInterceptorInterface BaconCommandInterceptorInterface;

typedef struct _BaconOutputFilter             BaconOutputFilter;
typedef struct _BaconOutputFilterInterface    BaconOutputFilterInterface;

typedef struct _BaconPromptProvider           BaconPromptProvider;
typedef struct _BaconPromptProviderInterface  BaconPromptProviderInterface;

typedef struct _BaconCompletionProvider          BaconCompletionProvider;
typedef struct _BaconCompletionProviderInterface BaconCompletionProviderInterface;

typedef struct _BaconDirectoryHook           BaconDirectoryHook;
typedef struct _BaconDirectoryHookInterface  BaconDirectoryHookInterface;

typedef struct _BaconVariableHook            BaconVariableHook;
typedef struct _BaconVariableHookInterface   BaconVariableHookInterface;

typedef struct _BaconJobHook                 BaconJobHook;
typedef struct _BaconJobHookInterface        BaconJobHookInterface;

typedef struct _BaconErrorHandler            BaconErrorHandler;
typedef struct _BaconErrorHandlerInterface   BaconErrorHandlerInterface;

typedef struct _BaconPipelineObserver          BaconPipelineObserver;
typedef struct _BaconPipelineObserverInterface BaconPipelineObserverInterface;

typedef struct _BaconSignalHandler           BaconSignalHandler;
typedef struct _BaconSignalHandlerInterface  BaconSignalHandlerInterface;

typedef struct _BaconStartupShutdown          BaconStartupShutdown;
typedef struct _BaconStartupShutdownInterface BaconStartupShutdownInterface;

/* ---- Module forward declarations (derivable) ---- */

typedef struct _BaconModule          BaconModule;
typedef struct _BaconModuleClass     BaconModuleClass;

/* ---- Final type forward declarations ---- */

typedef struct _BaconModuleManager   BaconModuleManager;
typedef struct _BaconModuleInfo      BaconModuleInfo;
typedef struct _BaconShell           BaconShell;
typedef struct _BaconParser          BaconParser;
typedef struct _BaconPipeline        BaconPipeline;
typedef struct _BaconPipelineStage   BaconPipelineStage;
typedef struct _BaconEnvironment     BaconEnvironment;
typedef struct _BaconHistory         BaconHistory;
typedef struct _BaconJobManager      BaconJobManager;
typedef struct _BaconConfig          BaconConfig;
typedef struct _BaconIoContext       BaconIoContext;
typedef struct _BaconGlob            BaconGlob;
typedef struct _BaconCommand         BaconCommand;
typedef struct _BaconExternalCommand BaconExternalCommand;
typedef struct _BaconCrispyCommand   BaconCrispyCommand;
typedef struct _BaconBashEval        BaconBashEval;
typedef struct _BaconAliasExec       BaconAliasExec;

/* ---- Boxed type forward declarations ---- */

typedef struct _BaconToken           BaconToken;
typedef struct _BaconRedirection     BaconRedirection;
typedef struct _BaconCompletion      BaconCompletion;
typedef struct _BaconPipelineResult  BaconPipelineResult;
typedef struct _BaconBashResult      BaconBashResult;

/* ---- BaconFlags ---- */

/**
 * BaconFlags:
 * @BACON_FLAG_NONE: No special flags.
 * @BACON_FLAG_LOGIN: Shell is a login shell.
 * @BACON_FLAG_INTERACTIVE: Shell is interactive.
 * @BACON_FLAG_POSIX: Strict POSIX compliance mode.
 * @BACON_FLAG_RESTRICTED: Restricted shell mode.
 * @BACON_FLAG_VERBOSE: Print commands before execution.
 * @BACON_FLAG_XTRACE: Print expanded commands (set -x).
 * @BACON_FLAG_ERREXIT: Exit on first error (set -e).
 * @BACON_FLAG_NOUNSET: Error on unset variables (set -u).
 * @BACON_FLAG_PIPEFAIL: Pipeline fails if any stage fails.
 * @BACON_FLAG_NOEXEC: Read but do not execute commands (set -n).
 *
 * Flags controlling shell behavior.
 */
typedef enum
{
    BACON_FLAG_NONE        = 0,
    BACON_FLAG_LOGIN       = 1 << 0,
    BACON_FLAG_INTERACTIVE = 1 << 1,
    BACON_FLAG_POSIX       = 1 << 2,
    BACON_FLAG_RESTRICTED  = 1 << 3,
    BACON_FLAG_VERBOSE     = 1 << 4,
    BACON_FLAG_XTRACE      = 1 << 5,
    BACON_FLAG_ERREXIT     = 1 << 6,
    BACON_FLAG_NOUNSET     = 1 << 7,
    BACON_FLAG_PIPEFAIL    = 1 << 8,
    BACON_FLAG_NOEXEC      = 1 << 9
} BaconFlags;

/* ---- BaconExitCode ---- */

/**
 * BaconExitCode:
 * @BACON_EXIT_SUCCESS: Successful execution.
 * @BACON_EXIT_FAILURE: General failure.
 * @BACON_EXIT_MISUSE: Misuse of shell command.
 * @BACON_EXIT_CANNOT_EXEC: Command found but not executable.
 * @BACON_EXIT_NOT_FOUND: Command not found.
 * @BACON_EXIT_SIGNAL_BASE: Base value for signal exits (128 + signal).
 *
 * Standard exit codes for shell commands.
 */
typedef enum
{
    BACON_EXIT_SUCCESS     = 0,
    BACON_EXIT_FAILURE     = 1,
    BACON_EXIT_MISUSE      = 2,
    BACON_EXIT_CANNOT_EXEC = 126,
    BACON_EXIT_NOT_FOUND   = 127,
    BACON_EXIT_SIGNAL_BASE = 128
} BaconExitCode;

/* ---- BaconError ---- */

/**
 * BACON_ERROR:
 *
 * Error domain for bacon operations.
 */
#define BACON_ERROR (bacon_error_quark())

GQuark bacon_error_quark (void);

/**
 * BaconError:
 * @BACON_ERROR_PARSE: Command parsing failed.
 * @BACON_ERROR_EXEC: Command execution failed.
 * @BACON_ERROR_IO: I/O error (redirection, pipe, etc.).
 * @BACON_ERROR_NOT_FOUND: Command or file not found.
 * @BACON_ERROR_COMPILE: Crispy script compilation failed.
 * @BACON_ERROR_PERMISSION: Permission denied.
 * @BACON_ERROR_PIPE: Pipe creation or operation failed.
 * @BACON_ERROR_GLOB: Glob expansion failed.
 * @BACON_ERROR_CONFIG: Configuration error.
 *
 * Error codes for the %BACON_ERROR domain.
 */
typedef enum
{
    BACON_ERROR_PARSE,
    BACON_ERROR_EXEC,
    BACON_ERROR_IO,
    BACON_ERROR_NOT_FOUND,
    BACON_ERROR_COMPILE,
    BACON_ERROR_PERMISSION,
    BACON_ERROR_PIPE,
    BACON_ERROR_GLOB,
    BACON_ERROR_CONFIG
} BaconError;

/* ---- BaconTokenType ---- */

/**
 * BaconTokenType:
 * @BACON_TOKEN_WORD: A word (command, argument, variable expansion, etc.).
 * @BACON_TOKEN_PIPE: Pipe operator (|).
 * @BACON_TOKEN_AND: Logical AND (&&).
 * @BACON_TOKEN_OR: Logical OR (||).
 * @BACON_TOKEN_SEMICOLON: Command separator (;).
 * @BACON_TOKEN_AMPERSAND: Background operator (&).
 * @BACON_TOKEN_REDIRECT_IN: Input redirection (<).
 * @BACON_TOKEN_REDIRECT_OUT: Output redirection (>).
 * @BACON_TOKEN_REDIRECT_APPEND: Append redirection (>>).
 * @BACON_TOKEN_REDIRECT_ERR: Stderr redirection (2>).
 * @BACON_TOKEN_HEREDOC: Here-document (<<).
 * @BACON_TOKEN_LPAREN: Left parenthesis (().
 * @BACON_TOKEN_RPAREN: Right parenthesis ()).
 * @BACON_TOKEN_NEWLINE: Newline separator.
 * @BACON_TOKEN_EOF: End of input.
 *
 * Token types produced by the lexer.
 */
typedef enum
{
    BACON_TOKEN_WORD,
    BACON_TOKEN_PIPE,
    BACON_TOKEN_AND,
    BACON_TOKEN_OR,
    BACON_TOKEN_SEMICOLON,
    BACON_TOKEN_AMPERSAND,
    BACON_TOKEN_REDIRECT_IN,
    BACON_TOKEN_REDIRECT_OUT,
    BACON_TOKEN_REDIRECT_APPEND,
    BACON_TOKEN_REDIRECT_ERR,
    BACON_TOKEN_HEREDOC,
    BACON_TOKEN_LPAREN,
    BACON_TOKEN_RPAREN,
    BACON_TOKEN_NEWLINE,
    BACON_TOKEN_EOF
} BaconTokenType;

/* ---- BaconRedirectionMode ---- */

/**
 * BaconRedirectionMode:
 * @BACON_REDIR_INPUT: Input redirection (<).
 * @BACON_REDIR_OUTPUT: Output redirection (>).
 * @BACON_REDIR_APPEND: Append output (>>).
 * @BACON_REDIR_ERR_OUTPUT: Stderr redirection (2>).
 * @BACON_REDIR_ERR_APPEND: Stderr append (2>>).
 * @BACON_REDIR_HEREDOC: Here-document (<<).
 * @BACON_REDIR_HERESTRING: Here-string (<<<).
 *
 * Modes for I/O redirections.
 */
typedef enum
{
    BACON_REDIR_INPUT,
    BACON_REDIR_OUTPUT,
    BACON_REDIR_APPEND,
    BACON_REDIR_ERR_OUTPUT,
    BACON_REDIR_ERR_APPEND,
    BACON_REDIR_HEREDOC,
    BACON_REDIR_HERESTRING
} BaconRedirectionMode;

G_END_DECLS

#endif /* BACON_TYPES_H */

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
typedef struct _BaconStructuredData  BaconStructuredData;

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
 * @BACON_FLAG_ALLEXPORT: Auto-export all variable assignments (set -a).
 * @BACON_FLAG_NOTIFY: Immediate background job notification (set -b).
 * @BACON_FLAG_NOCLOBBER: Prevent > from overwriting files (set -C).
 * @BACON_FLAG_NOGLOB: Disable filename globbing (set -f).
 * @BACON_FLAG_HASHALL: Hash commands on lookup (set -h).
 * @BACON_FLAG_MONITOR: Job control (set -m).
 * @BACON_FLAG_HISTEXPAND: Enable ! history expansion (set -H).
 * @BACON_FLAG_PHYSICAL: Physical paths for cd/pwd (set -P).
 * @BACON_FLAG_IGNOREEOF: Ignore Ctrl+D (EOF).
 * @BACON_FLAG_NOCASEGLOB: Case-insensitive globbing.
 * @BACON_FLAG_DOTGLOB: Glob matches dotfiles.
 * @BACON_FLAG_NULLGLOB: Unmatched globs expand to nothing.
 * @BACON_FLAG_FAILGLOB: Unmatched globs produce an error.
 * @BACON_FLAG_GLOBSTAR: ** recursive glob.
 * @BACON_FLAG_EXTGLOB: Extended glob patterns.
 * @BACON_FLAG_LASTPIPE: Last pipe stage runs in current shell.
 * @BACON_FLAG_CHECKJOBS: Warn about running jobs on exit.
 * @BACON_FLAG_VI: Readline vi editing mode (`set -o vi`).
 * @BACON_FLAG_EMACS: Readline emacs editing mode (`set -o emacs`).
 *
 * Flags controlling shell behavior.  %BACON_FLAG_VI and
 * %BACON_FLAG_EMACS are mutually exclusive; enabling one clears the
 * other.  They persist the user's `set -o` choice across readline
 * initialisation (RC files run before `rl_initialize()`).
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
    BACON_FLAG_NOEXEC      = 1 << 9,
    BACON_FLAG_ALLEXPORT   = 1 << 10,  /* -a: auto-export all assignments */
    BACON_FLAG_NOTIFY      = 1 << 11,  /* -b: immediate background job notification */
    BACON_FLAG_NOCLOBBER   = 1 << 12,  /* -C: prevent > from overwriting */
    BACON_FLAG_NOGLOB      = 1 << 13,  /* -f: disable filename globbing */
    BACON_FLAG_HASHALL     = 1 << 14,  /* -h: hash commands on lookup */
    BACON_FLAG_MONITOR     = 1 << 15,  /* -m: job control */
    BACON_FLAG_HISTEXPAND  = 1 << 16,  /* -H: enable ! history expansion */
    BACON_FLAG_PHYSICAL    = 1 << 17,  /* -P: physical paths for cd/pwd */
    BACON_FLAG_IGNOREEOF   = 1 << 18,  /* ignore Ctrl+D */
    BACON_FLAG_NOCASEGLOB  = 1 << 19,  /* case-insensitive globbing */
    BACON_FLAG_DOTGLOB     = 1 << 20,  /* glob matches dotfiles */
    BACON_FLAG_NULLGLOB    = 1 << 21,  /* unmatched globs expand to nothing */
    BACON_FLAG_FAILGLOB    = 1 << 22,  /* unmatched globs produce error */
    BACON_FLAG_GLOBSTAR    = 1 << 23,  /* ** recursive glob */
    BACON_FLAG_EXTGLOB     = 1 << 24,  /* extended glob patterns */
    BACON_FLAG_LASTPIPE    = 1 << 25,  /* last pipe stage in current shell */
    BACON_FLAG_CHECKJOBS   = 1 << 26,  /* warn about running jobs on exit */
    BACON_FLAG_VI          = 1 << 27,  /* set -o vi: readline vi editing mode */
    BACON_FLAG_EMACS       = 1 << 28   /* set -o emacs: readline emacs editing mode */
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
 * @BACON_TOKEN_REDIRECT_BOTH: Redirect stdout+stderr (&>).
 * @BACON_TOKEN_REDIRECT_BOTH_APPEND: Append stdout+stderr (&>>).
 * @BACON_TOKEN_HEREDOC: Here-document (<<).
 * @BACON_TOKEN_HERESTRING: Here-string (<<<).
 * @BACON_TOKEN_PIPE_STDERR: Pipe stdout+stderr (|&).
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
    BACON_TOKEN_REDIRECT_BOTH,
    BACON_TOKEN_REDIRECT_BOTH_APPEND,
    BACON_TOKEN_HEREDOC,
    BACON_TOKEN_HERESTRING,
    BACON_TOKEN_PIPE_STDERR,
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

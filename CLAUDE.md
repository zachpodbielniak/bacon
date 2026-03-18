# bacon — Bourne-Ascended C Orchestration in a Nutshell

## Build

- `make` for release, `make DEBUG=1` for debug
- `make test` to run tests (282 tests across 15 suites)
- `make modules` to build plugins
- `make clean` to clean
- `make install-deps` to install system dependencies

## Architecture

- Three-file build system: config.mk, rules.mk, Makefile
- Library: libbacon-1.0 (static + shared)
- Binary: bacon (entry point: src/main.c)
- Modules: .so plugins in modules/
- Tests: tests/test-*.c, compiled and linked against libbacon-1.0

## Code Style

- C standard: gnu89 (`-std=gnu89`)
- GObject conventions: G_DECLARE_FINAL_TYPE, G_DECLARE_DERIVABLE_TYPE, G_DECLARE_INTERFACE
- All public symbols use `bacon_` prefix (types: `Bacon`, macros: `BACON_`)
- Variables declared at top of blocks (no C99 inline declarations)
- Comments: `/* */` only (no `//`)
- License: AGPL-3.0-or-later on every file
- Zero warnings policy — no suppressing warnings, fix the code

## Key Types

- **BaconShell** — top-level shell, owns main loop, REPL, env, history, jobs, modules, parser
- **BaconParser** — tokenizer + expander: variables, braces, history, ANSI-C quoting, tilde, globs
- **BaconPipeline** — chain of pipeline stages with I/O redirection and job control
- **BaconModule** — abstract base for plugins
- **BaconModuleManager** — plugin lifecycle + hook dispatch
- **BaconExecutable** — interface for anything runnable (external, crispy, bash-eval, alias)
- **BaconCommand** — base class for builtins (cd, export, alias, echo, test, set, etc.)
- 13 hook GInterfaces for module extensibility

## Built-in Commands

All builtins are GObject subclasses of BaconCommand with `run()`, `get_name()`, `get_usage()`, `get_help()`:

`cd`, `export`, `alias`, `unalias`, `source`/`.`, `history`, `jobs`, `type`, `set`, `exit`,
`echo`, `printf`, `read`, `test`/`[`, `eval`, `trap`, `wait`, `umask`

### `cd` specifics

- Searches `$CDPATH` (colon-separated) for relative paths not starting with `/` or `.`
- Prints resolved path when found via CDPATH (bash behavior)
- Updates `$PWD` and `$OLDPWD`
- Tab completion is CDPATH-aware (full deep completion support)

### `set` specifics

- Short flags: `-e` (errexit), `-x` (xtrace), `-u` (nounset), `-v` (verbose), `-n` (noexec)
- Long options via `-o NAME`: pipefail, errexit, nounset, noexec, verbose, xtrace, vi, emacs
- `+` prefix unsets: `set +e`, `set +o vi`
- vi/emacs mode sets `rl_variable_bind("editing-mode", ...)` and reads `rl_editing_mode` (0=vi, 1=emacs)

## Shell Language Features

### Expansion Pipeline (order matters)

1. History expansion (`!!`, `!$`, `!^`, `!*`, `!N`, `!-N`, `!string`)
2. Alias expansion
3. **Compound command detection BEFORE variable expansion** — critical so loop bodies see `$i` unexpanded until each iteration
4. Variable expansion: `$VAR`, `${VAR}`, `$1`–`$9` (positional params), and all `${VAR...}` forms
5. Tilde expansion
6. Brace expansion
7. C code detection (crispy)
8. Tokenize + parse

### Variable Expansion Forms

`${#VAR}`, `${VAR:-default}`, `${VAR:=default}`, `${VAR:+value}`, `${VAR:?msg}`,
`${VAR:offset}`, `${VAR:offset:length}`,
`${VAR#pat}`, `${VAR##pat}`, `${VAR%pat}`, `${VAR%%pat}`,
`${VAR/pat/rep}`, `${VAR//pat/rep}`,
`${VAR^}`, `${VAR^^}`, `${VAR,}`, `${VAR,,}`

Note: `${VAR:-default}` is the default-value operator, NOT negative substring. `${VAR:5:3}` for offset+length.

### Brace Expansion

`{a,b,c}`, `{prefix}{a,b}`, `{1..10}`, `{1..10..2}`, `{a..z}`, `{A..Z}`

### History Expansion

`!!`, `!$`, `!^`, `!*`, `!N`, `!-N`, `!string`

### ANSI-C Quoting

`$'...'` with `\n`, `\t`, `\r`, `\a`, `\b`, `\e`, `\f`, `\v`, `\\`, `\'`, `\xHH`, `\0nnn`

### Control Flow

- `if COND; then BODY; [elif COND; then BODY;]... [else BODY;] fi`
- `for VAR in LIST; do BODY; done`
- `while COND; do BODY; done`
- `until COND; do BODY; done`
- `case WORD in PAT) BODY;; ... esac` — supports glob patterns and `|` alternation
- Shell functions: `name() { BODY; }` — positional params `$1`, `$2`, etc. available in body

### Shell Comments

Lines starting with `#` (after optional whitespace) are silently ignored. Exit code 0.

## Positional Parameters

Shell functions receive arguments as `$1`, `$2`, etc. (single-digit, stored as env vars with keys `"1"`, `"2"`). The variable expansion engine handles `$N` for digit N. Multi-digit positional params require `${10}` etc. (not yet supported).

## $BACON_ARGS

`$BACON_ARGS` is read at startup (before option parsing) and appended to CLI argv. Parsed with `g_shell_parse_argv()` (shell quoting rules). Useful when bacon is invoked via `$SHELL` by tools that don't pass custom args:

```bash
export BACON_ARGS="--login --norc"
```

Implemented in `merge_bacon_args()` in `src/main.c`.

## Testing

GLib GTest framework. Tests in `tests/`. Run with `make test`.

Test files:
- `test-parser.c` — tokenizer, tilde/variable expansion basics
- `test-parser-expansion.c` — brace expansion, history expansion, ANSI-C quoting, variable string manipulation (51 tests)
- `test-builtins.c` — cd, export, alias
- `test-new-builtins.c` — echo, test/[, unalias, umask (29 tests)
- `test-cdpath.c` — cd CDPATH support, CDPATH tab completion (14 tests)
- `test-set-command.c` — set short flags, long -o options, vi/emacs mode (21 tests)
- `test-control-flow.c` — if/elif/else, for loops, while/until, case, shell functions, variable assignment (24 tests)
- `test-tab-complete.c` — tab completion engine, CDPATH completion (43 tests)
- `test-environment.c` — environment variable operations
- `test-history.c` — history add/get/search
- `test-module.c` — module loading and interfaces
- `test-lsp-analysis.c` — language server analysis

## Commits

Use Conventional Commits: `feat:`, `fix:`, `docs:`, `chore:`, `test:`, `refactor:`, etc.

## Scripts

bacon scripts use the `.strip` extension ("a strip of bacon"). Run with:

```bash
bacon deploy.strip
```

Or with a shebang (`#!/usr/bin/env bacon`) and `chmod +x`.

## Dependencies

- GLib/GObject/GIO/GModule (required)
- readline (required)
- json-glib (required)
- libyaml (required)
- crispy (bundled submodule)
- yaml-glib (bundled submodule)

## Known Issues / Gotchas

- `${VAR:-N}` is default-value, NOT negative substring offset (bash syntax `${VAR: -N}` with space not supported)
- Single-digit positional params only (`$1`–`$9`); multi-digit needs `${10}` which is not yet implemented
- `for x in ;` (empty list with leading semicolon) is not parsed correctly — the `;` is treated as a list item. Use `for x in; do` or simply omit the empty-list case.
- Ctrl+C discards the current line in interactive mode (expected behavior)
- Module CFLAGS must use single-quoted paths in Makefiles to avoid make variable expansion

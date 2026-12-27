# bacon — Bourne-Ascended C Orchestration in a Nutshell

## Build

- `make` for release, `make DEBUG=1` for debug
- `make test` or `make tests` to run the complete test suite
- `make modules` to build plugins
- `make clean` to clean
- `make install-deps` to install system dependencies

## Architecture

- Three-file build system: config.mk, rules.mk, Makefile
- Library: libbacon-1.0 (static + shared)
- Binary: bacon (entry point: src/main.c)
- Modules: .so plugins in modules/
- Tests: tests/test-*.c, auto-discovered via Makefile wildcard, linked against libbacon-1.0

## Shell Features (implemented)

- Arithmetic: `$(( ))` integer expansion
- Command substitution: `$(...)` and `` `...` ``, evaluated in the current shell (functions/aliases/builtins/vars visible)
- Process substitution: `<(cmd)` and `>(cmd)`
- Here-strings `<<<`, heredocs `<<`/`<<-` (tab-stripped) with quoted-delimiter literal mode
- Conditional expression: `[[ ]]` with file tests (`-e -f -d -r -w -x -s -L -h -p -S -b -c`), string ops, `=~` regex with `BASH_REMATCH`, `&&`/`||`/`!`
- Arrays (indexed) via `declare -a`/`arr=(...)`, `${arr[i]}`, `${#arr[@]}`, `${arr[@]}`
- Glob expansion of unquoted words (per-token quote flag suppresses globbing of quoted metachars)
- `${var/pat/rep}` glob replacement with `#`/`%` anchors; full `${var...}` form set
- Redirection: `> >> < 2> &> |&`, `noclobber` (`set -C`) protection
- Module hook dispatch: error, signal, input/output filter, command interceptor, prompt, completion, directory, variable, job, pipeline observer, startup/shutdown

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

All builtins are GObject subclasses of BaconCommand with `run()`, `get_name()`, `get_usage()`, `get_help()`, registered by `bacon_shell_register_default_builtins()` in `src/core/bacon-builtins.c`:

`cd`, `export`, `alias`, `unalias`, `source`/`.`, `history`, `jobs`, `type`, `set`, `exit`,
`echo`, `printf`, `read`, `test`/`[`, `eval`, `trap`, `wait`, `umask`, `pwd`, `pushd`, `popd`,
`dirs`, `unset`, `command`, `true`/`:`, `false`, `shift`, `exec`, `hash`, `let`, `help`, `bg`,
`fg`, `kill`, `disown`, `declare`/`typeset`, `readonly`, `local`, `return`, `break`, `continue`,
`bind`, `builtin`, `getopts`, `mapfile`/`readarray`, `which`

The documented set is kept in sync with the code by `tests/test-docs-consistency.c` (`/docs/builtins-registered`).

### `which` specifics

- `which [-a|--all] [--] name ...`: alias, shell function, builtin, then executable regular files on the shell's PATH; `-a` reports every match in order, including repeated PATH entries.
- Names containing `/` are checked directly; empty PATH entries mean the current directory, and unset PATH has no fallback (matching the shell resolver).
- Status 0 means all names found, 1 means at least one missing, and 2 means invalid arguments; `-h`/`--help` includes examples, and `--license` prints AGPL licensing.
- C REPL symbols and the unimplemented function-directory resolver are not reported as shell commands.
- Bash alias import skips Fedora's exact `which2.sh` Bash wrapper so the native builtin remains available; custom aliases are preserved and `/etc` is not modified.

### `hash` specifics

- `hash [-r] [name ...]`: list, remember, or forget resolved PATH locations. Lookup hashes automatically on first search.
- The table lives on the shell (shared with `bacon_shell_lookup_command`); assigning PATH flushes it, as does `hash -r`.
- A hashed path that is no longer an executable regular file is forgotten and PATH is walked again.
- Names containing `/` are not hashed. Empty PATH entries mean the current directory; unset PATH has no fallback.
- `hash NAME` searches the shell PATH, not the process PATH. Without a shell (unit tests) the command keeps a private cache and uses `g_find_program_in_path`.

### `cd` specifics

- Searches `$CDPATH` (colon-separated) for relative paths not starting with `/` or `.`
- Prints resolved path when found via CDPATH (bash behavior)
- Updates `$PWD` and `$OLDPWD`
- Tab completion is CDPATH-aware (full deep completion support)

### `set` specifics

- Short flags: `-e` (errexit), `-x` (xtrace), `-u` (nounset), `-v` (verbose), `-n` (noexec)
- Long options via `-o NAME`: pipefail, errexit, nounset, noexec, verbose, xtrace, vi, emacs
- `+` prefix unsets: `set +e`, `set +o vi`
- vi/emacs mode is mutually exclusive: `set -o vi` sets `BACON_FLAG_VI` (clears `BACON_FLAG_EMACS`), binds `rl_variable_bind("editing-mode", ...)` and `rl_set_keymap_from_edit_mode()`, and is re-applied after `rl_initialize()` so an RC-file `set -o vi` survives REPL startup. Listing prefers the flags, else `rl_editing_mode` (0=vi, 1=emacs). `bacon -o vi` / `bacon -o emacs` set the same flags at construction.

### `wait` specifics

- Without arguments, waits for all background jobs tracked by the job manager
- Accepts `%N` job specs (resolved via `bacon_job_manager_get_job`) and plain numeric PIDs
- Returns the last waited job's exit status (`128 + signum` for signal termination)
- Finished jobs are removed from the job table (bash semantics); an unknown `%N` or non-child PID yields status `127`

## Shell Language Features

### Expansion Pipeline (order matters)

1. History expansion (`!!`, `!$`, `!^`, `!*`, `!N`, `!-N`, `!string`), of typed text only. Text that bacon runs on its own account goes through `bacon_shell_run_script()` (`src/core/bacon-shell-private.h`), never `bacon_shell_execute_line()`
2. Alias expansion
3. **Compound command detection BEFORE variable expansion** — critical so loop bodies see `$i` unexpanded until each iteration
4. Brace expansion
5. Tilde expansion
6. Variable/substitution expansion with `bacon_parser_expand_shell_words()`; expanded quotes and operators stay data, and an assignment's value is never split
7. C code detection (crispy)
8. Tokenize + parse

A pass that reads text before tokenization never tracks quotes by toggling a flag at `"`: a quote inside `$( )` belongs to the substitution. Ask `bacon_scan_quoted()` / `bacon_scan_substitution()` (`src/core/bacon-scan-private.h`). The same file says where a statement, a compound command or the list in one ends: never look for `done`, `fi` or `]]` with a string search. Syntax is split first and values are expanded after, so that a value never becomes an operator; `[[ ]]` does it in `src/core/bacon-cond.c`.

### Variable Expansion Forms

`${#VAR}`, `${VAR:-default}`, `${VAR:=default}`, `${VAR:+value}`, `${VAR:?msg}`,
`${VAR:offset}`, `${VAR:offset:length}`,
`${VAR#pat}`, `${VAR##pat}`, `${VAR%pat}`, `${VAR%%pat}`,
`${VAR/pat/rep}`, `${VAR//pat/rep}`,
`${VAR^}`, `${VAR^^}`, `${VAR,}`, `${VAR,,}`

Also without the colon (`${VAR-default}`, `=`, `+`, `?`), `${VAR: -N}`, `${@:n:m}`, `${arr[@]:n:m}`, `${!VAR}` and `${!prefix*}`.

Note: `${VAR:-default}` is the default-value operator, NOT negative substring. `${VAR:5:3}` for offset+length.

`expand_braced()` in `bacon-parser.c` reads a name, then its subscript, then the operator: never look for an operator with a search through the text. An error goes through `bacon_shell_report_expansion_error()`, which abandons the command. Patterns are expanded with `bacon_cond_expand()`.

### Assignments and numbers

`NAME=`, `NAME+=`, `NAME[i]+=` and `NAME=( )` are recognised by `bacon_scan_assignment()`, and the value is stored through `assigned_value()` in `bacon-shell.c`, which knows appending and the integer attribute; the builtins that assign go through `bacon_shell_read_assignment()`. Text that is data becomes a number with `bacon_parser_eval_integer()`, which expands nothing in it, so that a value never runs a command.

Whether a character is a byte is the shell's `LC_ALL`/`LC_CTYPE`/`LANG` (`counts_characters()`), never the locale of the process, which is the host's. Whether a line is a whole command is one question with one answer, `goes_on()` in `bacon-shell.c`, for scripts and for the prompt.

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

A compound command, an assignment or a function may be a part of a pipeline, and a compound command may have redirections and `&` after it (`source_pipeline()`, `run_compound()`). A command whose status is looked at runs through `run_condition()`, which keeps `set -e` out of it. In a child that goes on as the shell call `bacon_shell_enter_child()` first.

### Forking

The host may have threads, so between `fork()` and `exec` only async-signal-safe calls are allowed: no `g_*`, no `malloc()`, no `printf()`, no GObject cast. Describe the child before the fork with a `BaconChild` (`src/core/bacon-child-private.h`). For a copy of the shell use `bacon_shell_start_script()`, never a bare `fork()`: it starts `bacon --subshell` when there are other threads. New state of a shell belongs in `bacon_shell_save_state()` / `_restore_state()`. `tests/test-threaded-host.c` hangs its hosts on a violation, and every row of `test-shell-compat.c` runs a second time beside another thread.

### Shell Comments

Unquoted `#` at a token boundary starts a comment, removed before expansion and statement splitting. Quoted, escaped and within-word hashes remain literal.

## Positional Parameters

Shell functions receive arguments as `$1`, `$2`, etc. (single-digit, stored as env vars with keys `"1"`, `"2"`). The variable expansion engine handles `$N` for digit N. Multi-digit positional params work via `${10}` etc.; bare `$10` is parsed as `$1` followed by a literal `0` (bash-compatible).

## $BACON_ARGS

`$BACON_ARGS` is read at startup (before option parsing) and appended to CLI argv. Parsed with `g_shell_parse_argv()` (shell quoting rules). Useful when bacon is invoked via `$SHELL` by tools that don't pass custom args:

```bash
export BACON_ARGS="--login --norc"
```

Implemented in `merge_bacon_args()` in `src/main.c`.

## Testing

GLib GTest framework. Tests in `tests/`. Run with `make test`.

`make test` runs each binary in TAP mode and aggregates per-case results:
each suite prints `PASS name (N/N cases)` or `FAIL name (X/N cases)` with
the failing `not ok /case/path` lines indented underneath, then a final
`Results: S/S suites passed, C/C cases passed` line. `make test VERBOSE=1`
dumps the full per-case TAP output for every suite.

Test files:
- `test-which.c` — which output, namespace precedence, all PATH matches, explicit paths, empty/unset PATH, and argument errors
- `test-threaded-host.c` — children of a host whose threads hold locks, with a watchdog
- `test-main-command.c` — `bacon -c TEXT` from its command line, in an ASCII and a UTF-8 locale
- `test-shell-compat.c` — each command run by bacon and by bash, comparing output and status; add a row for any splitting, quoting or expansion fix
- `test-parser.c` — tokenizer, tilde/variable expansion basics
- `test-parser-expansion.c` — brace expansion, history expansion, ANSI-C quoting, variable string manipulation, glob-based `${var/pat/rep}` with `#`/`%` anchors
- `test-builtins.c` — cd, export, alias
- `test-new-builtins.c` — echo, test/[, unalias, umask
- `test-new-builtins-2.c`, `test-new-builtins-3.c` — additional builtins (declare, readonly, local, return, break, continue, bind, `declare -n` namerefs, etc.)
- `test-mapfile.c` — `mapfile`/`readarray` line-to-array builtin (`-t`, `-n`, `-O`, `-s`, `-d`, `-u`, default array name)
- `test-cdpath.c` — cd CDPATH support, CDPATH tab completion
- `test-set-command.c` — set short flags, long -o options, vi/emacs mode
- `test-control-flow.c` — if/elif/else, for loops (incl. empty-list edge cases), while/until, case, shell functions, variable assignment
- `test-shell-features.c` — subshells, brace groups, heredocs (incl. multiple per line), nesting-aware semicolon splitting
- `test-advanced-features.c` — command/process substitution (in-shell `$()`, `` ` ``, `<()`/`>()`), aliases in substitution
- `test-double-bracket.c` — `[[ ]]` file-test parity with the `test` builtin (`-L -h -p -S -b -c` etc.), string/regex/and-or-not
- `test-glob.c` — pathname glob expansion (per-token quote flag, no-match-literal, bracket/`?` classes, dot-rule)
- `test-pipeline-exec.c` — end-to-end pipeline execution (multi-stage, `wc`, pipefail, `|&` merge, SIGPIPE, stdin-redir+pipe)
- `test-job-runtime.c` — real background jobs (`&`, `wait`/`wait %N`, `kill %N`, `disown`, numbering, reaping)
- `test-structured-pipeline.c` — the structured_pipeline module, whose source it includes: which pipelines it takes
- `test-redirections.c` — I/O redirection, fd duplication, heredocs
- `test-tab-complete.c` — tab completion engine, CDPATH completion
- `test-environment.c` — environment variable operations
- `test-history.c` — history add/get/search
- `test-structured-data.c` — structured data (YAML/JSON) boxing
- `test-module.c` — module loading and interfaces
- `test-module-dispatch.c` — hook dispatch to implementing modules (error, signal, input filter, prompt, variable; first-claim and priority order)
- `test-hotpath.c` — command-path hash (auto-hash, PATH flush, stale re-search, slash names, shell PATH), expansion fast-path identity, env set-same no-op
- `test-docs-consistency.c` — guards CLAUDE.md builtin list against code drift
- `test-lsp-analysis.c`, `test-lsp-document.c`, `test-lsp-region.c`, `test-lsp-region-analyzer.c` — language server analysis

## Commits

Use Conventional Commits: `feat:`, `fix:`, `docs:`, `chore:`, `test:`, `refactor:`, etc.
Do not push unless asked, except that a version bump is always pushed with its tag (see
Versioning).

## Versioning

The version lives in `config.mk` (`VERSION_MAJOR`, `VERSION_MINOR`, `VERSION_MICRO`) and every
release on master carries an annotated tag `v<MAJOR>.<MINOR>.<MICRO>` (e.g. `v0.1.1`) on the
commit that sets it. `config.mk` feeds `-DBACON_VERSION*` (so `bacon --version`), the shared
library's file name and soname.

- **Micro** (+1): every change landing on master that changes what is built: bug fixes, patches,
  small features, options, polish (`fix`, `perf`, small `feat`, `refactor`). Changes that touch
  only docs, tests or tooling (`docs`, `test`, `ci`, `chore`) do not bump; they ride with the
  next release.
- **Minor** (+1, micro back to 0): a major feature: a new subsystem, a new shell language
  feature family, a new module hook interface, or anything that breaks compatibility with
  earlier versions (shell behaviour scripts rely on, module/hook API, public C or GIR API).
- **Major**: never bumped without asking the user first. It also changes the soname
  (`libbacon-1.0.so.<MAJOR>`).
- `API_VERSION` (library/GIR namespace, `1.0`) is separate and not changed by these bumps.
- `src/bacon-version.h` and `src/main.c` carry `#ifndef` fallbacks used only when the
  `-D` flags are absent; when bumping, update `BACON_VERSION_STRING` and the fallback
  `BACON_VERSION_MAJOR/MINOR/MICRO` there too so the header matches `config.mk`.

One bump per landing, the highest kind it contains: a merge that brings in several changes
bumps once (minor if any is a major feature, else micro).

- **Every landing is released at once.** Each landing on master that changes the build is
  bumped, tagged and pushed immediately; nothing that changes the build waits on master
  untagged for a later release.
- **Merging a branch** (the usual case, from a `trees/` worktree): bump in the merge commit
  itself, so the tag marks the merge and the branch never carries a version:

  ```bash
  git merge --no-ff --no-commit feat/x     # resolve conflicts if any
  $EDITOR config.mk                        # bump VERSION_MINOR or VERSION_MICRO
  make clean all && make tests             # zero warnings, all suites pass
  git commit                               # merge message names the new version
  git tag -a v0.2.0 -m 'v0.2.0'
  git push origin master v0.2.0
  ```

  Fast-forward merges have no commit to hold the bump; use `--no-ff`. A merge that lands only
  docs/tests may fast-forward and is not tagged.
- **Working directly on master**: bump `config.mk` in the change's own commit (or, for a run of
  commits, in the last one), then tag that commit and push it with the tag.
- Tag only a commit whose `config.mk` matches the tag, after `make clean all` and `make tests`
  pass with zero warnings; never move or delete a pushed tag; a broken release is fixed by the
  next micro.

## Scripts

bacon scripts conventionally use the `.strip` extension ("a strip of bacon"). `.bacon`, `.bcon` and `.bcn` are also recognised by the editor tooling; the shell itself will run a file with any extension. Run with:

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

## Quoting

`bacon_parser_expand_variables()` runs **before** tokenisation, so it is
the one place that decides whether an expansion happens — and it has to
track quote state itself.

- Inside `'...'` **nothing** expands: not `$VAR`, `${VAR}`, `$(...)`,
  `$((...))`, backticks or process substitution. This is what POSIX says
  and it is what every tool that hands untrusted data to a shell relies
  on. bacon is documented for use as `$SHELL`, so a caller that carefully
  single-quotes a filename or a commit message and runs it through
  `$SHELL -c` is trusting exactly this.
- Inside `"..."` expansion **does** happen — a fix that suppressed both
  would break every ordinary script.
- A `'` inside `"..."` is an ordinary character and does not open a
  quoted region, or `"it's $HOME"` would stop interpolating.

The three expanders — variables, tilde, history — all track this the
same way. Variables did not, for a long time, and `$SHELL -c` on a
single-quoted string was arbitrary command execution.

A consequence worth knowing when reading `quote_heredoc_body()`: a
literal heredoc is wrapped in single quotes and that is the *whole* of
the suppression. It used to also backslash-escape `$`, `` ` `` and `\`,
compensating for the missing quote tracking; with real quotes that
second mechanism made `$VAR` arrive as `\$VAR`, because a backslash
inside single quotes is an ordinary character. Only an embedded `'`
needs the close-escape-reopen dance.

## Known Issues / Gotchas

- The current parser audit, regressions and remaining Bash compatibility gaps are in `docs/parser-audit.org`. `test-parser.c` now uses the real parser; `test-shell-compat.c` compares stdout/status against Bash.
- Shell dispatch and completion share `bacon_c_detect_looks_like_c()`. Whitespace followed by `--` or `++` is a shell argument, not sufficient evidence of C mutation.

- `${VAR:-N}` is default-value, NOT negative substring offset (bash syntax `${VAR: -N}` with space not supported)
- `${VAR/pat/rep}` uses glob (fnmatch) patterns, like bash: `a*` is greedy. To match literally, escape metacharacters.
- Bare `$10` is `$1` + literal `0`; use `${10}` for the tenth positional parameter (supported).
- Ctrl+C discards the current line in interactive mode (expected behavior)
- Module CFLAGS must use single-quoted paths in Makefiles to avoid make variable expansion
- `make -j` can race the shared library against `bacon-language-server`,
  which links against it: `file format not recognized`, or undefined
  `bacon_c_detect_*`. Re-running succeeds; the LSP target is missing a
  dependency on `libbacon-1.0.so`

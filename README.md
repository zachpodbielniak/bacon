# bacon — Bourne-Ascended C Orchestration in a Nutshell

**A GLib/GObject-native login shell where your commands are C functions.**

![License: AGPL-3.0](https://img.shields.io/badge/License-AGPL--3.0-blue.svg)
![Language: C](https://img.shields.io/badge/Language-C-grey.svg)
![Built with GLib](https://img.shields.io/badge/Built%20with-GLib-orange.svg)

---

## Overview

bacon is a login shell written in C with GLib/GObject. Commands can be C functions (compiled and cached instantly via [crispy](https://gitlab.com/zachpodbielniak/crispy)), external binaries, or inline bash — all interchangeable, all pipeable. Think of it as what IPython is to Python programmers, but for C.

Write a shell function in C, run it immediately, pipe it into `grep`, chain it with a bash one-liner — bacon doesn't care. Everything is a pipeline stage.

## Features

- **C is the scripting language** — write shell functions in C, compiled on-the-fly, cached by content hash
- **Bash is always there** — `bash()` helper, `!` prefix, seamless fallback
- **GObject all the way down** — shell, commands, pipelines, modules — all GObjects with signals and properties
- **First-class pipe support** — C functions, external binaries, and bash snippets in the same pipeline
- **Plugin modules** — GInterface-based hook system with auto-discovery and priority dispatch (13 hook interfaces, 20+ hook points)
- **Crispy integration** — on-the-fly C compilation with SHA256 caching, instant warm runs
- **Job control** — background jobs, fg/bg, signal handling
- **Shell builtins** — full set: `cd`, `export`, `alias`, `echo`, `printf`, `read`, `test`/`[`, `eval`, `trap`, `wait`, `unalias`, `umask`, `set`, `source`/`.`, `history`, `jobs`, `type`, `exit`
- **Control flow** — `if/elif/else/fi`, `for/do/done`, `while/until/do/done`, `case/esac`, shell functions
- **Expansions** — brace expansion `{a,b,c}` / `{1..10}` / `{a..z}`, history expansion `!!`/`!$`/`!N`, variable string manipulation `${VAR:-default}` / `${VAR#pat}` / `${VAR^^}` etc., ANSI-C quoting `$'...'`
- **CDPATH** — colon-separated directory search list for `cd`, with tab completion support
- **Editing modes** — readline vi mode (`set -o vi`) and emacs mode (`set -o emacs`)
- **Debugging** — `-x` trace mode, `--gdb` for stepping through C functions, `--generate-c` to inspect generated code, `--dump-tokens`/`--dump-ast` for parser debugging
- **POSIX-ish** — variable expansion, globbing, redirections, pipes, quoting, heredocs
- **XDG compliant** — config in `~/.config/bacon/`, data in `~/.local/share/bacon/`, cache in `~/.cache/bacon/`
- **Login shell ready** — can be set as `/etc/shells` login shell
- **`$BACON_ARGS`** — extra launch flags via environment, for `$SHELL` invocations

## Quick Start

```bash
git clone --recurse-submodules git@gitlab.com:zachpodbielniak/bacon.git
cd bacon
make
./build/release/bacon
```

## Building

### Make Targets

- `make` — release build
- `make DEBUG=1` — debug build
- `make DEBUG=1 ASAN=1` — with AddressSanitizer
- `make test` — run tests
- `make modules` — build first-party modules
- `make BUILD_GIR=1` — GObject Introspection
- `make install` — install to PREFIX
- `make clean` — clean build artifacts
- `make help` — all targets

### Dependencies

**Required:** GLib/GObject/GIO/GModule, readline, json-glib, libyaml

**Fedora:**
```bash
sudo dnf install gcc make glib2-devel readline-devel json-glib-devel libyaml-devel
```

Or use the built-in target:
```bash
make install-deps
```

**Ubuntu/Debian:**
```bash
sudo apt install build-essential libglib2.0-dev libreadline-dev libjson-glib-dev libyaml-dev
```

**Arch:**
```bash
sudo pacman -S base-devel glib2 readline
```

Bundled submodules (pulled automatically with `--recurse-submodules`):
- **crispy** — the C compilation engine
- **yaml-glib** — YAML parsing for config files

## Usage

### Interactive REPL

```
bacon> echo hello world
hello world
bacon> set -o vi
bacon> for i in a b c; do echo $i; done
a
b
c
```

### Scripts

bacon scripts use the `.strip` extension (a strip of bacon). Scripts can be executed directly with a shebang:

```bash
#!/usr/bin/env bacon
```

Make the script executable and run it:

```bash
chmod +x deploy.strip
./deploy.strip
```

Or pass it directly:

```bash
bacon deploy.strip
```

### One-liners

```bash
bacon -c "echo hello from bacon"
```

### Command-Line Options

| Flag | Description |
|------|-------------|
| `-c COMMAND` | Execute COMMAND and exit |
| `-i` | Force interactive mode |
| `-l` | Login shell mode |
| `-x` | Trace mode (print commands before execution) |
| `-e` | Exit on error |
| `-u` | Error on undefined variables |
| `-o OPTION` | Set a shell option (`pipefail`, `vi`, `emacs`, etc.) |
| `--norc` | Don't read RC files |
| `--gdb SCRIPT` | Compile C script and launch under gdb |
| `--generate-c NAME` | Print the generated C source for a function |
| `--dump-tokens LINE` | Tokenize LINE and dump the token stream |
| `--dump-ast LINE` | Parse LINE and dump the AST |
| `-M PATH` | Add a module search path |
| `-v` / `--version` | Print version and exit |
| `--license` | Print license and exit |

### `$BACON_ARGS`

Set extra launch flags via the environment — useful when bacon is invoked as `$SHELL` by tools (terminal emulators, tmux, screen, etc.) that don't pass custom arguments:

```bash
# Always start as a login shell with no RC files, regardless of how bacon is invoked
export BACON_ARGS="--login --norc"
```

The contents of `$BACON_ARGS` are parsed with shell quoting rules and **appended to** any CLI args already present. Both sets are processed identically.

## Writing C Shell Functions

Create a file at `~/.config/bacon/functions/greet.c`:

```c
#!/usr/bin/env crispy
#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc > 1)
        printf("Hello, %s!\n", argv[1]);
    else
        printf("Hello, world!\n");
    return 0;
}
```

Then use it like any other command:

```
bacon> greet Zach
Hello, Zach!
```

Functions are compiled on first use and cached by content hash — subsequent calls are instant.

## Shell Language Features

### Variable Expansion

| Syntax | Effect |
|--------|--------|
| `$VAR` / `${VAR}` | Simple expansion |
| `${#VAR}` | String length |
| `${VAR:-default}` | Use default if unset/empty |
| `${VAR:=default}` | Assign default if unset/empty |
| `${VAR:+value}` | Use value if set |
| `${VAR:?message}` | Error if unset/empty |
| `${VAR:offset}` | Substring from offset |
| `${VAR:offset:length}` | Substring with length |
| `${VAR#pattern}` | Strip shortest prefix match |
| `${VAR##pattern}` | Strip longest prefix match |
| `${VAR%pattern}` | Strip shortest suffix match |
| `${VAR%%pattern}` | Strip longest suffix match |
| `${VAR/pat/rep}` | Replace first occurrence |
| `${VAR//pat/rep}` | Replace all occurrences |
| `${VAR^}` | Uppercase first character |
| `${VAR^^}` | Uppercase all |
| `${VAR,}` | Lowercase first character |
| `${VAR,,}` | Lowercase all |
| `$1`, `$2`, ... | Positional parameters (in functions) |

### Brace Expansion

```bash
echo {a,b,c}          # a b c
echo file.{c,h}       # file.c file.h
echo {1..5}           # 1 2 3 4 5
echo {1..10..2}       # 1 3 5 7 9
echo {a..f}           # a b c d e f
```

### History Expansion

| Syntax | Effect |
|--------|--------|
| `!!` | Last command |
| `!$` | Last argument of previous command |
| `!^` | First argument of previous command |
| `!*` | All arguments of previous command |
| `!N` | Command number N |
| `!-N` | N commands back |
| `!string` | Most recent command starting with string |

### ANSI-C Quoting

```bash
echo $'hello\nworld'   # newline
echo $'\t'             # tab
echo $'\x41'           # hex: A
echo $'\101'           # octal: A
```

### Control Flow

```bash
# If / elif / else
if test -f file.txt; then
    echo "exists"
elif test -d file.txt; then
    echo "is a dir"
else
    echo "not found"
fi

# For loop
for i in one two three; do
    echo $i
done

# While loop
while test -f /tmp/lockfile; do
    sleep 1
done

# Until loop
until test -f /tmp/ready; do
    sleep 1
done

# Case statement
case $1 in
    start|begin)  echo "starting" ;;
    stop|end)     echo "stopping" ;;
    *)            echo "unknown"  ;;
esac

# Shell functions
greet() {
    echo "Hello, $1!"
}
greet world
```

### Shell Builtins

| Builtin | Description |
|---------|-------------|
| `cd [DIR]` | Change directory. Searches `$CDPATH` for relative paths. |
| `export [NAME[=VALUE]]` | Set/mark variables for export |
| `alias [NAME[=VALUE]]` | Define or list aliases |
| `unalias NAME` | Remove an alias |
| `echo [-n] [-e] [TEXT]` | Print text. `-n` no newline, `-e` escape sequences. |
| `printf FORMAT [ARGS]` | Formatted output |
| `read [-r] [-p PROMPT] VAR` | Read input into variable |
| `test EXPR` / `[ EXPR ]` | Evaluate conditional expressions |
| `eval [CMD]` | Evaluate string as shell command |
| `set [-/+oxeunv] [-o OPTION]` | Set/unset shell options and flags |
| `source FILE` / `. FILE` | Source a script file |
| `history [N]` | Show command history |
| `jobs` | List background jobs |
| `type NAME` | Show type of command |
| `trap CMD SIGNAL` | Set signal handler |
| `wait [PID]` | Wait for background jobs |
| `umask [MODE]` | Get/set file creation mask |
| `exit [N]` | Exit the shell with status N |

### The `set` Builtin

| Option | Short | Description |
|--------|-------|-------------|
| `-o errexit` | `-e` | Exit on non-zero exit status |
| `-o nounset` | `-u` | Error on undefined variables |
| `-o xtrace` | `-x` | Print commands before execution |
| `-o verbose` | `-v` | Print input lines as read |
| `-o noexec` | `-n` | Parse but don't execute |
| `-o pipefail` | | Pipeline fails if any stage fails |
| `-o vi` | | readline vi editing mode |
| `-o emacs` | | readline emacs editing mode (default) |

Use `set +o OPTION` or `set +FLAG` to unset.

### CDPATH

`cd` searches `$CDPATH` (colon-separated directory list) when the target is a relative path not starting with `/` or `.`:

```bash
export CDPATH="$HOME/projects:/srv/www"
cd myproject     # finds $HOME/projects/myproject
```

Tab completion is CDPATH-aware — `cd <TAB>` completes from both the current directory and all `$CDPATH` entries, including subdirectories.

## Bash Integration

Bash is always one keystroke away. Use the `!` prefix for quick one-liners:

```
bacon> !for i in 1 2 3; do echo $i; done
1
2
3
```

Or use the `bash()` helper for inline evaluation:

```
bacon> bash("find . -name '*.c' | wc -l")
```

Both forms participate fully in pipelines — mix C functions, external commands, and bash freely:

```
bacon> greet Zach | !tr '[:lower:]' '[:upper:]'
HELLO, ZACH!
```

## Module System

bacon has a GInterface-based plugin architecture with 13 hook interfaces and 20+ hook points. Modules are shared libraries (`.so`) loaded at startup from `~/.local/share/bacon/modules/` and the system module path.

### Hook Interfaces

- **BaconStartupShutdown** — shell lifecycle (init, teardown)
- **BaconPromptProvider** — custom prompt rendering
- **BaconInputFilter** — transform input before parsing
- **BaconOutputFilter** — transform output before display
- **BaconCompletionProvider** — tab completion sources
- **BaconCommandInterceptor** — intercept/rewrite commands before execution
- **BaconDirectoryHook** — react to directory changes
- **BaconVariableHook** — react to variable changes
- **BaconJobHook** — react to job state changes
- **BaconPipelineObserver** — observe pipeline execution
- **BaconSignalHandler** — custom signal handling
- **BaconErrorHandler** — custom error handling
- **BaconExecutable** — interface for anything runnable

### First-Party Modules

- **autosuggestions** — fish-style autosuggestions
- **bookmarks** — directory bookmarks
- **dbus** — D-Bus integration
- **direnv** — automatic environment switching
- **fzf** — fuzzy finder integration
- **git** — git status in prompt, branch info
- **gobject_inspector** — introspect GObjects at runtime
- **notify** — desktop notifications for long-running commands
- **syntax_highlight** — real-time syntax highlighting
- **systemd** — systemd unit helpers

### Writing a Module

A module is a GObject that implements one or more hook interfaces. The module manager discovers, loads, and dispatches hooks by priority.

```c
#include <bacon.h>

struct _MyModule {
    BaconModule parent;
};

G_DEFINE_TYPE_WITH_CODE(MyModule, my_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN, startup_shutdown_init))

static void
startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
    iface->startup = my_module_startup;
    iface->shutdown = my_module_shutdown;
}
```

## Debugging

bacon includes several debugging aids for development and troubleshooting:

**Trace mode** — see every command as it executes:
```
bacon> set -x
bacon> greet Zach
+ greet Zach
Hello, Zach!
```

**GDB integration** — step through your C functions in a debugger:
```bash
bacon --gdb greet Zach
```

**Inspect generated code** — see what crispy compiles:
```bash
bacon --generate-c greet
```

**Parser debugging** — dump the token stream or AST:
```bash
bacon --dump-tokens "greet Zach | !tr a-z A-Z"
bacon --dump-ast "greet Zach | !tr a-z A-Z"
```

## RC Files

| File | When sourced |
|------|-------------|
| `~/.bacon_profile` | Login shells (falls back to `~/.profile` if absent) |
| `~/.baconrc` | Interactive and login shells |
| `$BACON_ENV` | Non-interactive shells (if set) |

Skip RC files with `--norc`.

## Project Structure

```
bacon/
├── src/
│   ├── main.c                  # Entry point, CLI parsing, $BACON_ARGS
│   ├── bacon.h                  # Public umbrella header
│   ├── core/                   # Shell, parser, pipeline, config, jobs, history
│   ├── commands/               # Built-in commands (cd, alias, export, echo, ...)
│   ├── executables/            # Executable types (external, crispy, bash-eval, alias)
│   ├── interfaces/             # 13 GInterfaces for the hook system
│   ├── module/                 # Module base class and manager
│   └── boxed/                  # GBoxed types (tokens, completions, redirections, ...)
├── modules/                    # First-party plugin modules
├── tests/                      # GLib GTest suite (282 tests across 15 suites)
├── deps/                       # Bundled submodules (crispy, yaml-glib)
├── examples/                   # Example functions and configs
├── data/                       # Desktop files, shell registration
├── docs/                       # Documentation
├── config.mk                   # Build configuration
├── rules.mk                    # Build rules
├── Makefile                    # Top-level makefile
└── bacon-1.0.pc.in              # pkg-config template
```

## Architecture

bacon is built on the GObject type system. Everything is an object with a well-defined type hierarchy:

- **BaconShell** — the top-level shell object, owns the GLib main loop, readline integration, and dispatches input through the pipeline
- **BaconParser** — tokenizer and AST builder, handles quoting, variable expansion (including all `${VAR...}` forms), brace expansion, history expansion, ANSI-C quoting, globbing, redirections, and pipe syntax
- **BaconPipeline** — a chain of pipeline stages, each wrapping a BaconExecutable, with I/O redirection and job control
- **BaconExecutable** — a GInterface implemented by everything that can run: BaconExternalCommand, BaconCrispyCommand, BaconBashEval, BaconAliasExec
- **BaconModule** — abstract base class for plugins; concrete modules implement hook GInterfaces
- **BaconModuleManager** — discovers, loads, and manages modules; dispatches hook calls by priority

### Expansion Pipeline Order

Input passes through these stages in order before reaching the parser:

1. History expansion (`!!`, `!$`, `!N`, etc.)
2. Alias expansion
3. Compound command detection (if/for/while/until/case/functions — before variable expansion so loop variables work correctly)
4. Variable expansion (`$VAR`, `${VAR:-default}`, `$1`..`$9`, etc.)
5. Tilde expansion (`~`, `~user`)
6. Brace expansion (`{a,b,c}`, `{1..10}`)
7. C code detection (crispy function calls and declarations)
8. Tokenization and AST parsing

Signals and properties are used throughout for loose coupling — modules observe shell events without the core knowing about any specific module.

## Related Projects

- **[crispy](https://gitlab.com/zachpodbielniak/crispy)** — GLib-native C scripting tool (the compilation engine behind bacon's C functions)
- **[gst](https://gitlab.com/zachpodbielniak/gst)** — GObject Simple Terminal (shares the module architecture pattern)

## License

AGPL-3.0-or-later. See [LICENSE](LICENSE) for the full text.

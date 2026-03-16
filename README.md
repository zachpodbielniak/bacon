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
- **Debugging** — `-x` trace mode, `--gdb` for stepping through C functions, `--generate-c` to inspect generated code, `--dump-tokens`/`--dump-ast` for parser debugging
- **POSIX-ish** — variable expansion, globbing, redirections, pipes, quoting, heredocs
- **XDG compliant** — config in `~/.config/bacon/`, data in `~/.local/share/bacon/`, cache in `~/.cache/bacon/`
- **Login shell ready** — can be set as `/etc/shells` login shell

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

**Required:** GLib/GObject/GIO/GModule, readline

**Fedora:**
```bash
sudo dnf install gcc make glib2-devel readline-devel
```

**Ubuntu/Debian:**
```bash
sudo apt install build-essential libglib2.0-dev libreadline-dev
```

**Arch:**
```bash
sudo pacman -S base-devel glib2 readline
```

Bundled submodules (pulled automatically with `--recurse-submodules`):
- **crispy** — the C compilation engine
- **yaml-glib** — YAML parsing for config files

## Scripts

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

A `.strip` is a mix of anything — C function calls, bash one-liners, external commands, pipes — all in one file.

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

## Project Structure

```
bacon/
├── src/
│   ├── main.c                  # Entry point
│   ├── bacon.h                  # Public umbrella header
│   ├── core/                   # Shell, parser, pipeline, config, jobs, history
│   ├── commands/               # Built-in commands (cd, alias, export, jobs, ...)
│   ├── executables/            # Executable types (external, crispy, bash-eval, alias)
│   ├── interfaces/             # 13 GInterfaces for the hook system
│   ├── module/                 # Module base class and manager
│   └── boxed/                  # GBoxed types (tokens, completions, redirections, ...)
├── modules/                    # First-party plugin modules
├── tests/                      # GLib GTest suite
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
- **BaconParser** — tokenizer and AST builder, handles quoting, variable expansion, globbing, heredocs, and pipe syntax
- **BaconPipeline** — a chain of pipeline stages, each wrapping a BaconExecutable, with I/O redirection and job control
- **BaconExecutable** — a GInterface implemented by everything that can run: BaconExternalCommand, BaconCrispyCommand, BaconBashEval, BaconAliasExec
- **BaconModule** — abstract base class for plugins; concrete modules implement hook GInterfaces
- **BaconModuleManager** — discovers, loads, and manages modules; dispatches hook calls by priority

Signals and properties are used throughout for loose coupling — modules observe shell events without the core knowing about any specific module.

## Related Projects

- **[crispy](https://gitlab.com/zachpodbielniak/crispy)** — GLib-native C scripting tool (the compilation engine behind bacon's C functions)
- **[gst](https://gitlab.com/zachpodbielniak/gst)** — GObject Simple Terminal (shares the module architecture pattern)

## License

AGPL-3.0-or-later. See [LICENSE](LICENSE) for the full text.

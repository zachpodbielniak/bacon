# bacon — Bourne-Ascended C Orchestration in a Nutshell

## Build

- `make` for release, `make DEBUG=1` for debug
- `make test` to run tests
- `make modules` to build plugins
- `make clean` to clean

## Architecture

- Three-file build system: config.mk, rules.mk, Makefile
- Library: libbacon-1.0 (static + shared)
- Binary: bacon
- Modules: .so plugins in modules/

## Code Style

- C standard: gnu89 (`-std=gnu89`)
- GObject conventions: G_DECLARE_FINAL_TYPE, G_DECLARE_DERIVABLE_TYPE, G_DECLARE_INTERFACE
- All public symbols use `bacon_` prefix (types: `Bacon`, macros: `BACON_`)
- Variables declared at top of blocks (no C99 inline declarations)
- Comments: /* */ only (no //)
- License: AGPL-3.0-or-later on every file

## Key Types

- BaconShell — top-level shell, owns main loop
- BaconParser — tokenizer + AST builder
- BaconPipeline — chain of pipeline stages
- BaconModule — abstract base for plugins
- BaconModuleManager — plugin lifecycle + hook dispatch
- BaconExecutable — interface for anything runnable
- 13 hook interfaces for module extensibility

## Testing

GLib GTest framework. Tests in tests/. Run with `make test`.

## Commits

Use Conventional Commits: feat:, fix:, docs:, chore:, etc.

## Scripts

bacon scripts use the `.strip` extension ("a strip of bacon"). Run with:

```bash
bacon deploy.strip
```

Or with a shebang (`#!/usr/bin/env bacon`) and `chmod +x`.

## Dependencies

- GLib/GObject/GIO/GModule (required)
- readline (required)
- crispy (bundled submodule)
- yaml-glib (bundled submodule)

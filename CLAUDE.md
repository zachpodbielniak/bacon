# crsh — Crispy Shell

## Build

- `make` for release, `make DEBUG=1` for debug
- `make test` to run tests
- `make modules` to build plugins
- `make clean` to clean

## Architecture

- Three-file build system: config.mk, rules.mk, Makefile
- Library: libcrsh-1.0 (static + shared)
- Binary: crsh
- Modules: .so plugins in modules/

## Code Style

- C standard: gnu89 (`-std=gnu89`)
- GObject conventions: G_DECLARE_FINAL_TYPE, G_DECLARE_DERIVABLE_TYPE, G_DECLARE_INTERFACE
- All public symbols use `crsh_` prefix (types: `Crsh`, macros: `CRSH_`)
- Variables declared at top of blocks (no C99 inline declarations)
- Comments: /* */ only (no //)
- License: AGPL-3.0-or-later on every file

## Key Types

- CrshShell — top-level shell, owns main loop
- CrshParser — tokenizer + AST builder
- CrshPipeline — chain of pipeline stages
- CrshModule — abstract base for plugins
- CrshModuleManager — plugin lifecycle + hook dispatch
- CrshExecutable — interface for anything runnable
- 13 hook interfaces for module extensibility

## Testing

GLib GTest framework. Tests in tests/. Run with `make test`.

## Commits

Use Conventional Commits: feat:, fix:, docs:, chore:, etc.

## Dependencies

- GLib/GObject/GIO/GModule (required)
- readline (required)
- crispy (bundled submodule)
- yaml-glib (bundled submodule)

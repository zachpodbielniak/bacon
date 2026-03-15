# Makefile - CRSH (Crispy Shell)
# A GLib/GObject-native login shell with modular extensibility
#
# Copyright (C) 2026
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Usage:
#   make             - Build all (lib, crsh, modules)
#   make lib         - Build static and shared libraries
#   make crsh        - Build the crsh executable
#   make gir         - Generate GIR/typelib for introspection
#   make modules     - Build all modules
#   make test        - Run the test suite
#   make install     - Install to PREFIX
#   make clean       - Clean build artifacts
#   make DEBUG=1     - Build with debug symbols
#   make ASAN=1      - Build with AddressSanitizer
#   make UBSAN=1     - Build with UndefinedBehaviorSanitizer

.DEFAULT_GOAL := all
.PHONY: all lib crsh gir modules test deps check-deps

# Include configuration
include config.mk

# Check dependencies before anything else (skip for targets that don't need them)
SKIP_DEP_CHECK_TARGETS := install-deps help check-deps show-config clean clean-all
ifeq ($(filter $(SKIP_DEP_CHECK_TARGETS),$(MAKECMDGOALS)),)
$(foreach dep,$(DEPS_REQUIRED),$(call check_dep,$(dep)))
endif

# ── Source files: Library ────────────────────────────────────────────

LIB_SRCS := \
	src/crsh-types.c \
	src/interfaces/crsh-executable.c \
	src/interfaces/crsh-input-filter.c \
	src/interfaces/crsh-command-interceptor.c \
	src/interfaces/crsh-output-filter.c \
	src/interfaces/crsh-prompt-provider.c \
	src/interfaces/crsh-completion-provider.c \
	src/interfaces/crsh-directory-hook.c \
	src/interfaces/crsh-variable-hook.c \
	src/interfaces/crsh-job-hook.c \
	src/interfaces/crsh-error-handler.c \
	src/interfaces/crsh-pipeline-observer.c \
	src/interfaces/crsh-signal-handler.c \
	src/interfaces/crsh-startup-shutdown.c \
	src/module/crsh-module.c \
	src/module/crsh-module-manager.c \
	src/module/crsh-module-info.c \
	src/core/crsh-shell.c \
	src/core/crsh-parser.c \
	src/core/crsh-pipeline.c \
	src/core/crsh-pipeline-stage.c \
	src/core/crsh-environment.c \
	src/core/crsh-history.c \
	src/core/crsh-job-manager.c \
	src/core/crsh-config.c \
	src/core/crsh-io-context.c \
	src/core/crsh-glob.c \
	src/commands/crsh-command.c \
	src/commands/crsh-cd-command.c \
	src/commands/crsh-export-command.c \
	src/commands/crsh-alias-command.c \
	src/commands/crsh-source-command.c \
	src/commands/crsh-history-command.c \
	src/commands/crsh-jobs-command.c \
	src/commands/crsh-type-command.c \
	src/commands/crsh-set-command.c \
	src/commands/crsh-exit-command.c \
	src/executables/crsh-external-command.c \
	src/executables/crsh-crispy-command.c \
	src/executables/crsh-bash-eval.c \
	src/executables/crsh-alias-exec.c \
	src/boxed/crsh-token.c \
	src/boxed/crsh-redirection.c \
	src/boxed/crsh-completion.c \
	src/boxed/crsh-pipeline-result.c \
	src/boxed/crsh-bash-result.c

# ── Header files (for GIR scanner and installation) ──────────────────

LIB_HDRS := $(shell find src/ -name '*.h' 2>/dev/null)

# ── Dependency sources: yaml-glib ────────────────────────────────────

YAMLGLIB_SRCS := \
	deps/yaml-glib/src/yaml-builder.c \
	deps/yaml-glib/src/yaml-document.c \
	deps/yaml-glib/src/yaml-generator.c \
	deps/yaml-glib/src/yaml-gobject.c \
	deps/yaml-glib/src/yaml-mapping.c \
	deps/yaml-glib/src/yaml-node.c \
	deps/yaml-glib/src/yaml-parser.c \
	deps/yaml-glib/src/yaml-schema.c \
	deps/yaml-glib/src/yaml-sequence.c \
	deps/yaml-glib/src/yaml-serializable.c

# ── Dependency sources: crispy (interfaces + core, NOT main.c) ───────

CRISPY_SRCS := \
	deps/crispy/src/interfaces/crispy-compiler.c \
	deps/crispy/src/interfaces/crispy-cache-provider.c \
	deps/crispy/src/core/crispy-gcc-compiler.c \
	deps/crispy/src/core/crispy-file-cache.c \
	deps/crispy/src/core/crispy-plugin-engine.c \
	deps/crispy/src/core/crispy-script.c \
	deps/crispy/src/core/crispy-source-utils-private.c \
	deps/crispy/src/core/crispy-config-context.c \
	deps/crispy/src/core/crispy-config-loader.c

# ── Test sources ─────────────────────────────────────────────────────

TEST_SRCS := $(wildcard tests/test-*.c)

# ── Module directories ───────────────────────────────────────────────

MODULE_DIRS := $(wildcard modules/*)

# ── Object file mappings ─────────────────────────────────────────────

LIB_OBJS := $(patsubst src/%.c,$(OBJDIR)/%.o,$(LIB_SRCS))
YAMLGLIB_OBJS := $(patsubst deps/%.c,$(OBJDIR)/deps/%.o,$(YAMLGLIB_SRCS))
CRISPY_OBJS := $(patsubst deps/%.c,$(OBJDIR)/deps/%.o,$(CRISPY_SRCS))
MAIN_OBJ := $(OBJDIR)/main.o
TEST_OBJS := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(TEST_SRCS))
TEST_BINS := $(patsubst tests/%.c,$(OUTDIR)/%,$(TEST_SRCS))

# Include build rules
include rules.mk

# ── Default target ───────────────────────────────────────────────────

all: src/crsh-version.h deps/crispy/src/crispy-version.h lib crsh
ifeq ($(BUILD_MODULES),1)
all: modules
endif
ifeq ($(BUILD_GIR),1)
all: gir
endif

# ── Build dependencies (yaml-glib, crispy) ───────────────────────────

deps: $(YAMLGLIB_OBJS) $(CRISPY_OBJS)

# ── Build the library ────────────────────────────────────────────────

lib: src/crsh-version.h deps/crispy/src/crispy-version.h \
     $(OUTDIR)/$(LIB_STATIC) $(OUTDIR)/$(LIB_SHARED_FULL) \
     $(OUTDIR)/crsh-$(API_VERSION).pc

# ── Build the executable ─────────────────────────────────────────────

crsh: lib $(OUTDIR)/crsh

# ── Build GIR/typelib ────────────────────────────────────────────────

gir: $(OUTDIR)/$(GIR_FILE) $(OUTDIR)/$(TYPELIB_FILE)

# ── Build all modules ────────────────────────────────────────────────

modules: lib $(OUTDIR)/modules
	@for dir in $(MODULE_DIRS); do \
		if [ -d "$$dir" ] && [ -f "$$dir/Makefile" ]; then \
			echo "Building module: $$(basename $$dir)"; \
			$(MAKE) -C "$$dir" \
				OUTDIR=$(abspath $(OUTDIR)/modules) \
				LIBDIR=$(abspath $(OUTDIR)) \
				CFLAGS='$(MODULE_CFLAGS)' \
				LDFLAGS='$(MODULE_LDFLAGS)'; \
		fi; \
	done

# ── Build and run tests ──────────────────────────────────────────────

# Build individual test binaries
$(OUTDIR)/test-%: $(OBJDIR)/tests/test-%.o $(OUTDIR)/$(LIB_SHARED_FULL)
	$(CC) -o $@ $< $(TEST_LDFLAGS)

test: lib $(TEST_BINS)
	@echo "Running tests..."
	@failed=0; \
	total=0; \
	passed=0; \
	for test in $(TEST_BINS); do \
		total=$$((total + 1)); \
		echo "  Running $$(basename $$test)..."; \
		if LD_LIBRARY_PATH=$(OUTDIR) $$test; then \
			echo "    PASS"; \
			passed=$$((passed + 1)); \
		else \
			echo "    FAIL"; \
			failed=$$((failed + 1)); \
		fi; \
	done; \
	echo ""; \
	echo "Results: $$passed/$$total passed"; \
	if [ $$failed -gt 0 ]; then \
		echo "$$failed test(s) failed"; \
		exit 1; \
	else \
		echo "All tests passed"; \
	fi

# ── Check dependencies ───────────────────────────────────────────────

check-deps:
	@echo "Checking dependencies..."
	@for dep in $(DEPS_REQUIRED); do \
		if $(PKG_CONFIG) --exists $$dep; then \
			ver=$$($(PKG_CONFIG) --modversion $$dep 2>/dev/null); \
			echo "  $$dep: OK ($$ver)"; \
		else \
			echo "  $$dep: MISSING"; \
		fi; \
	done

# ── Help ──────────────────────────────────────────────────────────────

.PHONY: help
help:
	@echo "CRSH - Crispy Shell"
	@echo ""
	@echo "Build targets:"
	@echo "  all          - Build library, executable, and modules (default)"
	@echo "  lib          - Build static and shared libraries"
	@echo "  crsh         - Build the crsh executable"
	@echo "  gir          - Generate GObject Introspection data"
	@echo "  modules      - Build all first-party modules"
	@echo "  deps         - Build yaml-glib and crispy dependencies"
	@echo "  test         - Build and run the test suite"
	@echo "  install      - Install to PREFIX ($(PREFIX))"
	@echo "  uninstall    - Remove installed files"
	@echo "  clean        - Remove build artifacts for current build type"
	@echo "  clean-all    - Remove all build directories"
	@echo ""
	@echo "Build options (set on command line):"
	@echo "  DEBUG=1         - Enable debug build (-g -O0)"
	@echo "  ASAN=1          - Enable AddressSanitizer"
	@echo "  UBSAN=1         - Enable UndefinedBehaviorSanitizer"
	@echo "  BUILD_GIR=1     - Enable GObject Introspection generation"
	@echo "  BUILD_TESTS=0   - Disable test building"
	@echo "  BUILD_MODULES=0 - Disable module building"
	@echo "  PREFIX=path     - Set installation prefix (default: /usr/local)"
	@echo ""
	@echo "Utility targets:"
	@echo "  install-deps  - Install build dependencies (auto-detects distro)"
	@echo "  check-deps    - Check for required pkg-config dependencies"
	@echo "  show-config   - Show current build configuration"
	@echo "  help          - Show this help message"
	@echo ""
	@echo "Library:  lib$(PROJECT_NAME)-$(API_VERSION).so.$(VERSION)"
	@echo "Binary:   crsh"

# ── Dependency tracking (incremental builds) ─────────────────────────
# Skip when cleaning to avoid regenerating headers that clean will delete

ALL_DEPS := $(LIB_OBJS:.o=.d) $(YAMLGLIB_OBJS:.o=.d) $(CRISPY_OBJS:.o=.d)
ifneq ($(MAIN_OBJ),)
ALL_DEPS += $(MAIN_OBJ:.o=.d)
endif

ifeq ($(filter clean clean-all,$(MAKECMDGOALS)),)
-include $(ALL_DEPS)
endif

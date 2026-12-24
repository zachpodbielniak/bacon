# Makefile - BACON (Bourne-Ascended C Orchestration in a Nutshell)
# A GLib/GObject-native login shell with modular extensibility
#
# Copyright (C) 2026
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Usage:
#   make             - Build all (lib, bacon, modules)
#   make lib         - Build static and shared libraries
#   make bacon        - Build the bacon executable
#   make gir         - Generate GIR/typelib for introspection
#   make modules     - Build all modules
#   make test        - Run the test suite
#   make install     - Install to PREFIX
#   make clean       - Clean build artifacts
#   make DEBUG=1     - Build with debug symbols
#   make ASAN=1      - Build with AddressSanitizer
#   make UBSAN=1     - Build with UndefinedBehaviorSanitizer

.DEFAULT_GOAL := all
.PHONY: all lib bacon gir modules lsp test deps check-deps

# Include configuration
include config.mk

# Check dependencies before anything else (skip for targets that don't need them)
SKIP_DEP_CHECK_TARGETS := install-deps help check-deps show-config clean clean-all
ifeq ($(filter $(SKIP_DEP_CHECK_TARGETS),$(MAKECMDGOALS)),)
$(foreach dep,$(DEPS_REQUIRED),$(call check_dep,$(dep)))
endif

# ── Source files: Library ────────────────────────────────────────────

LIB_SRCS := \
	src/bacon-types.c \
	src/interfaces/bacon-executable.c \
	src/interfaces/bacon-input-filter.c \
	src/interfaces/bacon-command-interceptor.c \
	src/interfaces/bacon-output-filter.c \
	src/interfaces/bacon-prompt-provider.c \
	src/interfaces/bacon-completion-provider.c \
	src/interfaces/bacon-directory-hook.c \
	src/interfaces/bacon-variable-hook.c \
	src/interfaces/bacon-job-hook.c \
	src/interfaces/bacon-error-handler.c \
	src/interfaces/bacon-pipeline-observer.c \
	src/interfaces/bacon-signal-handler.c \
	src/interfaces/bacon-startup-shutdown.c \
	src/module/bacon-module.c \
	src/module/bacon-module-manager.c \
	src/module/bacon-module-info.c \
	src/core/bacon-shell.c \
	src/core/bacon-parser.c \
	src/core/bacon-scan.c \
	src/core/bacon-cond.c \
	src/core/bacon-pipeline.c \
	src/core/bacon-child.c \
	src/core/bacon-subshell.c \
	src/core/bacon-pipeline-stage.c \
	src/core/bacon-environment.c \
	src/core/bacon-history.c \
	src/core/bacon-job-manager.c \
	src/core/bacon-config.c \
	src/core/bacon-io-context.c \
	src/core/bacon-glob.c \
	src/commands/bacon-command.c \
	src/commands/bacon-cd-command.c \
	src/commands/bacon-export-command.c \
	src/commands/bacon-alias-command.c \
	src/commands/bacon-source-command.c \
	src/commands/bacon-history-command.c \
	src/commands/bacon-jobs-command.c \
	src/commands/bacon-type-command.c \
	src/commands/bacon-which-command.c \
	src/commands/bacon-set-command.c \
	src/commands/bacon-exit-command.c \
	src/commands/bacon-echo-command.c \
	src/commands/bacon-printf-command.c \
	src/commands/bacon-read-command.c \
	src/commands/bacon-test-command.c \
	src/commands/bacon-eval-command.c \
	src/commands/bacon-trap-command.c \
	src/commands/bacon-wait-command.c \
	src/commands/bacon-unalias-command.c \
	src/commands/bacon-umask-command.c \
	src/commands/bacon-pwd-command.c \
	src/commands/bacon-pushd-command.c \
	src/commands/bacon-unset-command.c \
	src/commands/bacon-command-command.c \
	src/commands/bacon-true-command.c \
	src/commands/bacon-false-command.c \
	src/commands/bacon-shift-command.c \
	src/commands/bacon-exec-command.c \
	src/commands/bacon-hash-command.c \
	src/commands/bacon-let-command.c \
	src/commands/bacon-help-command.c \
	src/commands/bacon-bg-command.c \
	src/commands/bacon-fg-command.c \
	src/commands/bacon-kill-command.c \
	src/commands/bacon-disown-command.c \
	src/commands/bacon-builtin-command.c \
	src/commands/bacon-getopts-command.c \
	src/commands/bacon-declare-command.c \
	src/commands/bacon-readonly-command.c \
	src/commands/bacon-local-command.c \
	src/commands/bacon-return-command.c \
	src/commands/bacon-break-command.c \
	src/commands/bacon-continue-command.c \
	src/commands/bacon-bind-command.c \
	src/commands/bacon-mapfile-command.c \
	src/executables/bacon-external-command.c \
	src/executables/bacon-crispy-command.c \
	src/executables/bacon-bash-eval.c \
	src/executables/bacon-alias-exec.c \
	src/boxed/bacon-token.c \
	src/boxed/bacon-redirection.c \
	src/boxed/bacon-completion.c \
	src/boxed/bacon-pipeline-result.c \
	src/boxed/bacon-bash-result.c \
	src/boxed/bacon-structured-data.c \
	src/core/bacon-builtins.c \
	src/core/bacon-c-detect.c \
	src/core/bacon-tab-complete.c

# ── Header files (for GIR scanner and installation) ──────────────────

LIB_HDRS := $(shell find src/ -name '*.h' 2>/dev/null)

# ── Dependency sources: yaml-glib ────────────────────────────────────

# Wildcarded rather than hand-listed: the previous explicit list silently
# went stale every time the submodule was bumped, and a new upstream file
# showed up only as an undefined-reference link failure. Everything under
# deps/yaml-glib/src is library code.
YAMLGLIB_SRCS := $(wildcard $(YAMLGLIB_DIR)/src/*.c)

# ── Dependency sources: crispy (interfaces + core, NOT main.c) ───────

# Wildcarded for the same reason as YAMLGLIB_SRCS above. crispy's own
# main.c lives at deps/crispy/src/main.c, outside both of these
# directories, so it is excluded without needing to be filtered out.
CRISPY_SRCS := \
	$(wildcard $(CRISPY_DIR)/src/interfaces/*.c) \
	$(wildcard $(CRISPY_DIR)/src/core/*.c)

# ── C detection module (shared between shell and LSP) ──────────────
C_DETECT_SRC := src/core/bacon-c-detect.c
C_DETECT_OBJ := $(OBJDIR)/core/bacon-c-detect.o

# ── LSP Server ─────────────────────────────────────────────────────
LSP_SRCS     := $(wildcard lsp/*.c)
LSP_OBJS     := $(patsubst lsp/%.c,$(OBJDIR)/lsp/%.o,$(LSP_SRCS))
LSP_LIB_OBJS := $(filter-out $(OBJDIR)/lsp/main.o,$(LSP_OBJS))
LSP_BIN      := $(OUTDIR)/bacon-language-server

# ── Test sources ─────────────────────────────────────────────────────

CORE_TEST_SRCS := $(filter-out tests/test-lsp-%.c,$(wildcard tests/test-*.c))
LSP_TEST_SRCS  := $(wildcard tests/test-lsp-*.c)

# ── Module directories ───────────────────────────────────────────────

MODULE_DIRS := $(wildcard modules/*)

# The sandbox builtin isolates commands in Linux namespaces (clone(2) flags,
# mount(2) with MS_* flags); other kernels have no equivalent API, so it is
# built on Linux only. A FreeBSD sandbox would be its own module, on jails.
ifneq ($(shell uname -s),Linux)
MODULE_DIRS := $(filter-out modules/sandbox,$(MODULE_DIRS))
endif

# ── Object file mappings ─────────────────────────────────────────────

LIB_OBJS := $(patsubst src/%.c,$(OBJDIR)/%.o,$(LIB_SRCS))
YAMLGLIB_OBJS := $(patsubst $(YAMLGLIB_DIR)/%.c,$(OBJDIR)/deps/yaml-glib/%.o,$(YAMLGLIB_SRCS))
CRISPY_OBJS := $(patsubst $(CRISPY_DIR)/%.c,$(OBJDIR)/deps/crispy/%.o,$(CRISPY_SRCS))
MAIN_OBJ := $(OBJDIR)/main.o
CORE_TEST_OBJS := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(CORE_TEST_SRCS))
CORE_TEST_BINS := $(patsubst tests/%.c,$(OUTDIR)/%,$(CORE_TEST_SRCS))
LSP_TEST_OBJS  := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(LSP_TEST_SRCS))
LSP_TEST_BINS  := $(patsubst tests/%.c,$(OUTDIR)/%,$(LSP_TEST_SRCS))
TEST_BINS      := $(CORE_TEST_BINS) $(LSP_TEST_BINS)

# Include build rules
include rules.mk

# ── Default target ───────────────────────────────────────────────────

all: src/bacon-version.h $(CRISPY_DIR)/src/crispy-version.h lib bacon lsp
ifeq ($(BUILD_MODULES),1)
all: modules
endif
ifeq ($(BUILD_GIR),1)
all: gir
endif

# ── Build dependencies (yaml-glib, crispy) ───────────────────────────

deps: $(YAMLGLIB_OBJS) $(CRISPY_OBJS)

# ── Build the library ────────────────────────────────────────────────

lib: src/bacon-version.h $(CRISPY_DIR)/src/crispy-version.h \
     $(OUTDIR)/$(LIB_STATIC) $(OUTDIR)/$(LIB_SHARED_FULL) \
     $(OUTDIR)/bacon-$(API_VERSION).pc

# ── Build only the static library (for embedding in CMacs) ──────────

.PHONY: lib-static
lib-static: src/bacon-version.h $(CRISPY_DIR)/src/crispy-version.h \
            $(OUTDIR)/$(LIB_STATIC)

# ── Build the executable ─────────────────────────────────────────────

bacon: lib $(OUTDIR)/bacon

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

# LSP test binaries (link LSP library objects + main lib, excluding lsp/main.o)
$(OUTDIR)/test-lsp-%: $(OBJDIR)/tests/test-lsp-%.o $(LSP_LIB_OBJS) $(OUTDIR)/$(LIB_SHARED_FULL)
	$(CC) -o $@ $< $(LSP_LIB_OBJS) $(TEST_LDFLAGS)

# Core test binaries
$(OBJDIR)/tests/test-bashrc-aliases.o: src/main.c src/bacon-version.h $(CRISPY_DIR)/src/crispy-version.h
$(OBJDIR)/tests/test-structured-pipeline.o: $(wildcard modules/structured_pipeline/*.[ch])

$(OUTDIR)/test-%: $(OBJDIR)/tests/test-%.o $(OUTDIR)/$(LIB_SHARED_FULL)
	$(CC) -o $@ $< $(TEST_LDFLAGS)

.PHONY: tests
tests: test

# The program is a part of what is tested: it runs the copies of a shell that
# is in a process with threads.
test: lib lsp $(OUTDIR)/bacon $(TEST_BINS)
	@echo "Running tests..."
	@failed_suites=0; total_suites=0; passed_suites=0; \
	total_cases=0; passed_cases=0; failed_cases=0; \
	tap=$$(mktemp); \
	trap 'rm -f "$$tap"' EXIT INT TERM; \
	for test in $(TEST_BINS); do \
		total_suites=$$((total_suites + 1)); \
		name=$$(basename $$test); \
		LD_LIBRARY_PATH=$(OUTDIR) $$test --tap </dev/null >"$$tap" 2>&1; \
		rc=$$?; \
		cases=$$(sed -n 's/^1\.\.\([0-9][0-9]*\)/\1/p' "$$tap" | head -1); \
		cases=$${cases:-0}; \
		total_cases=$$((total_cases + cases)); \
		if [ -n "$(VERBOSE)" ]; then \
			sed 's/^/    /' "$$tap"; \
		fi; \
		if [ $$rc -eq 0 ]; then \
			passed_suites=$$((passed_suites + 1)); \
			passed_cases=$$((passed_cases + cases)); \
			echo "  PASS  $$name  ($$cases/$$cases cases)"; \
		else \
			nfail=$$(grep -cE 'not ok ' "$$tap" || true); \
			[ $$nfail -gt $$cases ] && nfail=$$cases; \
			failed_suites=$$((failed_suites + 1)); \
			failed_cases=$$((failed_cases + nfail)); \
			passed_cases=$$((passed_cases + cases - nfail)); \
			echo "  FAIL  $$name  ($$((cases - nfail))/$$cases cases)"; \
			grep -E 'not ok ' "$$tap" | sed 's/^/        /'; \
		fi; \
	done; \
	echo ""; \
	echo "Results: $$passed_suites/$$total_suites suites passed, $$passed_cases/$$total_cases cases passed"; \
	if [ $$failed_suites -gt 0 ]; then \
		echo "$$failed_suites suite(s) failed, $$failed_cases case(s) failed"; \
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
	@echo "BACON - Bourne-Ascended C Orchestration in a Nutshell"
	@echo ""
	@echo "Build targets:"
	@echo "  all          - Build library, executable, and modules (default)"
	@echo "  lib          - Build static and shared libraries"
	@echo "  bacon         - Build the bacon executable"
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
	@echo "Binary:   bacon"

# ── Dependency tracking (incremental builds) ─────────────────────────
# Skip when cleaning to avoid regenerating headers that clean will delete

ALL_DEPS := $(LIB_OBJS:.o=.d) $(YAMLGLIB_OBJS:.o=.d) $(CRISPY_OBJS:.o=.d) $(LSP_OBJS:.o=.d) $(CORE_TEST_OBJS:.o=.d) $(LSP_TEST_OBJS:.o=.d)
ifneq ($(MAIN_OBJ),)
ALL_DEPS += $(MAIN_OBJ:.o=.d)
endif

ifeq ($(filter clean clean-all,$(MAKECMDGOALS)),)
# Which copy the vendored objects under OBJDIR were built from.
#
# Object paths are fixed regardless of YAMLGLIB_DIR / CRISPY_DIR, so switching copies leaves
# objects -- and .d files -- describing the other one.  A stale .d naming
# a source that no longer exists makes make fail during graph
# construction with "No rule to make target", before any recipe could
# have cleaned it up.  Hence a parse-time check rather than a rule:
# `-include' of the .d files happens at parse time too, and this has to
# win that race.
_yaml-glib_stamp := $(OBJDIR)/deps/.yaml-glib-dir
_yaml-glib_prev := $(shell cat $(_yaml-glib_stamp) 2>/dev/null)
ifneq ($(_yaml-glib_prev),$(YAMLGLIB_DIR))
$(shell rm -rf $(OBJDIR)/deps/yaml-glib)
$(shell mkdir -p $(dir $(_yaml-glib_stamp)) && printf '%s' '$(YAMLGLIB_DIR)' > $(_yaml-glib_stamp))
endif

_crispy_stamp := $(OBJDIR)/deps/.crispy-dir
_crispy_prev := $(shell cat $(_crispy_stamp) 2>/dev/null)
ifneq ($(_crispy_prev),$(CRISPY_DIR))
$(shell rm -rf $(OBJDIR)/deps/crispy)
$(shell mkdir -p $(dir $(_crispy_stamp)) && printf '%s' '$(CRISPY_DIR)' > $(_crispy_stamp))
endif

-include $(ALL_DEPS)
endif

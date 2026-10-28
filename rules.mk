# rules.mk - BACON Build Rules
# Pattern rules and common build recipes
#
# Copyright (C) 2026
# SPDX-License-Identifier: AGPL-3.0-or-later

# ── Source dependencies on generated headers ─────────────────────────
# ldconfig after a live install. Linux rebuilds its cache from ld.so.conf;
# FreeBSD's ldconfig run bare (or with a directory) *replaces* the loader
# hints with that list, dropping every directory ports registered (FFmpeg,
# gcc's runtime, ...) until the next boot -- -m merges LIBDIR in instead.
LDCONFIG = $(if $(filter FreeBSD,$(shell uname -s)),ldconfig -m $(LIBDIR),ldconfig)

$(LIB_OBJS) $(MAIN_OBJ): src/bacon-version.h $(CRISPY_DIR)/src/crispy-version.h

# ── Object file compilation ──────────────────────────────────────────

$(OBJDIR)/%.o: src/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/core/%.o: src/core/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/interfaces/%.o: src/interfaces/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/module/%.o: src/module/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/commands/%.o: src/commands/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/executables/%.o: src/executables/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/boxed/%.o: src/boxed/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# ── Test compilation ─────────────────────────────────────────────────

# LSP test compilation (must come before generic rule for precedence)
$(OBJDIR)/tests/test-lsp-%.o: tests/test-lsp-%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(TEST_CFLAGS) -Ilsp -MMD -MP -c $< -o $@

$(OBJDIR)/tests/%.o: tests/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(TEST_CFLAGS) -MMD -MP -c $< -o $@

# ── Dependency compilation: yaml-glib ────────────────────────────────

$(OBJDIR)/deps/yaml-glib/src/%.o: $(YAMLGLIB_DIR)/src/%.c | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# ── Dependency compilation: crispy ───────────────────────────────────

$(OBJDIR)/deps/crispy/src/interfaces/%.o: $(CRISPY_DIR)/src/interfaces/%.c $(CRISPY_DIR)/src/crispy-version.h | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/deps/crispy/src/core/%.o: $(CRISPY_DIR)/src/core/%.c $(CRISPY_DIR)/src/crispy-version.h | $(OBJDIR)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# ── Static library ───────────────────────────────────────────────────

$(OUTDIR)/$(LIB_STATIC): $(LIB_OBJS) $(YAMLGLIB_OBJS) $(CRISPY_OBJS)
	@$(MKDIR_P) $(dir $@)
	$(AR) rcs $@ $^

# ── Shared library ───────────────────────────────────────────────────

$(OUTDIR)/$(LIB_SHARED_FULL): $(LIB_OBJS) $(YAMLGLIB_OBJS) $(CRISPY_OBJS)
	@$(MKDIR_P) $(dir $@)
	$(CC) $(LDFLAGS_SHARED) -o $@ $^ $(LDFLAGS)
	cd $(OUTDIR) && ln -sf $(LIB_SHARED_FULL) $(LIB_SHARED_MAJOR)
	cd $(OUTDIR) && ln -sf $(LIB_SHARED_MAJOR) $(LIB_SHARED)

# ── Executable ───────────────────────────────────────────────────────

$(OUTDIR)/bacon: $(OBJDIR)/main.o $(OUTDIR)/$(LIB_STATIC)
	$(CC) -o $@ $(OBJDIR)/main.o \
		-Wl,--whole-archive $(OUTDIR)/$(LIB_STATIC) -Wl,--no-whole-archive \
		$(LDFLAGS) -Wl,-export-dynamic

# ── LSP Server target ─────────────────────────────────────────────

$(OBJDIR)/lsp/%.o: lsp/%.c | $(OBJDIR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Ilsp -MMD -MP -c $< -o $@

# Links against the *shared* library (-l$(LIB_NAME)), so that is what it
# must depend on.  Listing only the static lib let `make -j` start this
# link while libbacon-1.0.so was still being written, which surfaced as
# "file format not recognized" or undefined bacon_c_detect_* -- and went
# away on a re-run, which is what made it look flaky rather than wrong.
$(LSP_BIN): $(LSP_OBJS) $(OUTDIR)/$(LIB_STATIC) $(OUTDIR)/$(LIB_SHARED_FULL)
	@echo "  LINK    $@"
	$(CC) -o $@ $(LSP_OBJS) -L$(OUTDIR) -l$(LIB_NAME) $(LDFLAGS) -Wl,-rpath,'$$ORIGIN'

.PHONY: lsp
lsp: lib $(LSP_BIN)

# ── GIR generation ───────────────────────────────────────────────────

$(OUTDIR)/$(GIR_FILE): $(LIB_SRCS) $(LIB_HDRS) | $(OUTDIR)/$(LIB_SHARED_FULL)
	$(GIR_SCANNER) \
		--namespace=$(GIR_NAMESPACE) \
		--nsversion=$(GIR_VERSION) \
		--library=$(LIB_NAME) \
		--library-path=$(OUTDIR) \
		--include=GLib-2.0 \
		--include=GObject-2.0 \
		--include=Gio-2.0 \
		--pkg=glib-2.0 \
		--pkg=gobject-2.0 \
		--pkg=gio-2.0 \
		--output=$@ \
		--warn-all \
		-Isrc \
		$(LIB_HDRS) $(LIB_SRCS)

$(OUTDIR)/$(TYPELIB_FILE): $(OUTDIR)/$(GIR_FILE)
	$(GIR_COMPILER) --output=$@ $<

# ── Generated files ──────────────────────────────────────────────────

# Version header
#
# Generated, and therefore not tracked -- crispy and ai-glib already
# gitignore theirs.  While this one was in git, `make clean` deleting it
# left the working tree dirty, so cleaning a checkout looked like
# editing it.
#
# config.mk is a prerequisite because VERSION_MAJOR and its siblings live
# there: with only the .in named, a version bump relinks the library
# under the new soname while this header goes on reporting the old
# numbers, and BACON_CHECK_VERSION answers FALSE for a version the
# library genuinely is.
src/bacon-version.h: src/bacon-version.h.in config.mk
	sed \
		-e 's|@BACON_VERSION_MAJOR@|$(VERSION_MAJOR)|g' \
		-e 's|@BACON_VERSION_MINOR@|$(VERSION_MINOR)|g' \
		-e 's|@BACON_VERSION_MICRO@|$(VERSION_MICRO)|g' \
		-e 's|@BACON_VERSION@|$(VERSION)|g' \
		$< > $@

# Crispy version header
$(CRISPY_DIR)/src/crispy-version.h: $(CRISPY_DIR)/src/crispy-version.h.in
	sed \
		-e 's|@CRISPY_VERSION_MAJOR@|0|g' \
		-e 's|@CRISPY_VERSION_MINOR@|2|g' \
		-e 's|@CRISPY_VERSION_MICRO@|0|g' \
		-e 's|@CRISPY_VERSION@|0.2.0|g' \
		$< > $@

# pkg-config file
$(OUTDIR)/bacon-$(API_VERSION).pc: bacon-$(API_VERSION).pc.in | $(OUTDIR)
	sed \
		-e 's|@PREFIX@|$(PREFIX)|g' \
		-e 's|@LIBDIR@|$(LIBDIR)|g' \
		-e 's|@INCLUDEDIR@|$(INCLUDEDIR)|g' \
		-e 's|@VERSION@|$(VERSION)|g' \
		-e 's|@API_VERSION@|$(API_VERSION)|g' \
		$< > $@

# ── Directory creation ───────────────────────────────────────────────

$(BUILDDIR):
	@$(MKDIR_P) $(BUILDDIR)

$(OBJDIR): | $(BUILDDIR)
	@$(MKDIR_P) $(OBJDIR)
	@$(MKDIR_P) $(OBJDIR)/core
	@$(MKDIR_P) $(OBJDIR)/interfaces
	@$(MKDIR_P) $(OBJDIR)/module
	@$(MKDIR_P) $(OBJDIR)/commands
	@$(MKDIR_P) $(OBJDIR)/executables
	@$(MKDIR_P) $(OBJDIR)/boxed
	@$(MKDIR_P) $(OBJDIR)/tests
	@$(MKDIR_P) $(OBJDIR)/lsp
	@$(MKDIR_P) $(OBJDIR)/deps/yaml-glib/src
	@$(MKDIR_P) $(OBJDIR)/deps/crispy/src/core
	@$(MKDIR_P) $(OBJDIR)/deps/crispy/src/interfaces

$(OUTDIR):
	@$(MKDIR_P) $(OUTDIR)

$(OUTDIR)/modules:
	@$(MKDIR_P) $(OUTDIR)/modules

# ── Clean rules ──────────────────────────────────────────────────────

.PHONY: clean clean-all

clean:
	rm -rf $(BUILDDIR)/$(BUILD_TYPE)
	rm -f src/bacon-version.h
	rm -f $(CRISPY_DIR)/src/crispy-version.h

clean-all:
	rm -rf $(BUILDDIR)
	rm -f src/bacon-version.h
	rm -f $(CRISPY_DIR)/src/crispy-version.h

# ── Installation rules ───────────────────────────────────────────────

.PHONY: install install-lib install-bin install-lsp install-headers install-pc install-gir install-modules

install: install-lib install-bin install-headers install-pc
ifeq ($(BUILD_GIR),1)
install: install-gir
endif
ifeq ($(BUILD_MODULES),1)
install: install-modules
endif

install-bin: $(OBJDIR)/main.o $(OUTDIR)/$(LIB_STATIC)
	$(MKDIR_P) $(DESTDIR)$(BINDIR)
	$(CC) -o $(DESTDIR)$(BINDIR)/bacon $(OBJDIR)/main.o \
		-Wl,--whole-archive $(OUTDIR)/$(LIB_STATIC) -Wl,--no-whole-archive \
		$(LDFLAGS) -Wl,-export-dynamic
	chmod 755 $(DESTDIR)$(BINDIR)/bacon

install-lsp: $(LSP_BIN)
	$(MKDIR_P) $(DESTDIR)$(BINDIR)
	$(INSTALL) -m 755 $(LSP_BIN) $(DESTDIR)$(BINDIR)/

install-lib: $(OUTDIR)/$(LIB_STATIC) $(OUTDIR)/$(LIB_SHARED_FULL)
	$(MKDIR_P) $(DESTDIR)$(LIBDIR)
	$(INSTALL_DATA) $(OUTDIR)/$(LIB_STATIC) $(DESTDIR)$(LIBDIR)/
	$(INSTALL_PROGRAM) $(OUTDIR)/$(LIB_SHARED_FULL) $(DESTDIR)$(LIBDIR)/
	cd $(DESTDIR)$(LIBDIR) && ln -sf $(LIB_SHARED_FULL) $(LIB_SHARED_MAJOR)
	cd $(DESTDIR)$(LIBDIR) && ln -sf $(LIB_SHARED_MAJOR) $(LIB_SHARED)
	@if [ -z "$(DESTDIR)" ] && command -v ldconfig >/dev/null 2>&1; then \
		echo "Updating shared library cache..."; \
		$(LDCONFIG); \
	fi

install-headers:
	$(MKDIR_P) $(DESTDIR)$(INCLUDEDIR)/bacon
	$(INSTALL_DATA) src/bacon-version.h $(DESTDIR)$(INCLUDEDIR)/bacon/
	@for dir in core interfaces module commands executables boxed; do \
		if ls src/$$dir/*.h >/dev/null 2>&1; then \
			$(MKDIR_P) $(DESTDIR)$(INCLUDEDIR)/bacon/$$dir; \
			$(INSTALL_DATA) src/$$dir/*.h $(DESTDIR)$(INCLUDEDIR)/bacon/$$dir/; \
		fi; \
	done
	@if ls src/*.h >/dev/null 2>&1; then \
		$(INSTALL_DATA) src/*.h $(DESTDIR)$(INCLUDEDIR)/bacon/; \
	fi

install-pc: $(OUTDIR)/bacon-$(API_VERSION).pc
	$(MKDIR_P) $(DESTDIR)$(PKGCONFIGDIR)
	$(INSTALL_DATA) $(OUTDIR)/bacon-$(API_VERSION).pc $(DESTDIR)$(PKGCONFIGDIR)/

install-gir: $(OUTDIR)/$(GIR_FILE) $(OUTDIR)/$(TYPELIB_FILE)
	$(MKDIR_P) $(DESTDIR)$(GIRDIR)
	$(MKDIR_P) $(DESTDIR)$(TYPELIBDIR)
	$(INSTALL_DATA) $(OUTDIR)/$(GIR_FILE) $(DESTDIR)$(GIRDIR)/
	$(INSTALL_DATA) $(OUTDIR)/$(TYPELIB_FILE) $(DESTDIR)$(TYPELIBDIR)/

install-modules:
	$(MKDIR_P) $(DESTDIR)$(MODULEDIR)
	@for mod in $(OUTDIR)/modules/*.so; do \
		if [ -f "$$mod" ]; then \
			$(INSTALL_DATA) "$$mod" $(DESTDIR)$(MODULEDIR)/; \
		fi; \
	done

# ── Uninstall ────────────────────────────────────────────────────────

.PHONY: uninstall
uninstall:
	rm -f $(DESTDIR)$(BINDIR)/bacon
	rm -f $(DESTDIR)$(LIBDIR)/$(LIB_STATIC)
	rm -f $(DESTDIR)$(LIBDIR)/$(LIB_SHARED_FULL)
	rm -f $(DESTDIR)$(LIBDIR)/$(LIB_SHARED_MAJOR)
	rm -f $(DESTDIR)$(LIBDIR)/$(LIB_SHARED)
	rm -rf $(DESTDIR)$(INCLUDEDIR)/bacon
	rm -f $(DESTDIR)$(PKGCONFIGDIR)/bacon-$(API_VERSION).pc
	rm -f $(DESTDIR)$(GIRDIR)/$(GIR_FILE)
	rm -f $(DESTDIR)$(TYPELIBDIR)/$(TYPELIB_FILE)
	rm -rf $(DESTDIR)$(MODULEDIR)

# Always out of date, so the stamps above are re-evaluated every run.
.PHONY: FORCE
FORCE:

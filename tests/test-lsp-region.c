/*
 * test-lsp-region.c - Tests for BaconLspRegion boxed type
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <string.h>

#include "../lsp/bacon-lsp-region.h"
#include "../lsp/bacon-lsp-diagnostic.h"

/* ------------------------------------------------------------------ */
/* BaconLspRegion tests                                                */
/* ------------------------------------------------------------------ */

static void
test_region_new(void)
{
	BaconLspRegion *r;

	r = bacon_lsp_region_new(BACON_LSP_LANG_C, 0, 0, 5, 20,
	                         "int x = 42;", 0);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_C);
	g_assert_cmpuint(r->start_line, ==, 0);
	g_assert_cmpuint(r->start_col, ==, 0);
	g_assert_cmpuint(r->end_line, ==, 5);
	g_assert_cmpuint(r->end_col, ==, 20);
	g_assert_cmpstr(r->text, ==, "int x = 42;");
	g_assert_cmpuint(r->group_index, ==, 0);
	bacon_lsp_region_free(r);
}

static void
test_region_new_shell(void)
{
	BaconLspRegion *r;

	r = bacon_lsp_region_new(BACON_LSP_LANG_SHELL, 10, 0, 12, 15,
	                         "echo hello", 0);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_SHELL);
	g_assert_cmpuint(r->start_line, ==, 10);
	g_assert_cmpuint(r->end_line, ==, 12);
	g_assert_cmpstr(r->text, ==, "echo hello");
	bacon_lsp_region_free(r);
}

static void
test_region_copy(void)
{
	BaconLspRegion *r;
	BaconLspRegion *copy;

	r = bacon_lsp_region_new(BACON_LSP_LANG_C, 1, 2, 3, 4,
	                         "gint x;", 1);
	copy = bacon_lsp_region_copy(r);

	g_assert_nonnull(copy);
	g_assert_true(copy != r);
	g_assert_cmpint(copy->language, ==, r->language);
	g_assert_cmpuint(copy->start_line, ==, r->start_line);
	g_assert_cmpuint(copy->start_col, ==, r->start_col);
	g_assert_cmpuint(copy->end_line, ==, r->end_line);
	g_assert_cmpuint(copy->end_col, ==, r->end_col);
	g_assert_cmpstr(copy->text, ==, r->text);
	g_assert_cmpuint(copy->group_index, ==, r->group_index);

	/* Verify deep copy (different string buffers) */
	g_assert_true(copy->text != r->text);

	bacon_lsp_region_free(r);
	bacon_lsp_region_free(copy);
}

static void
test_region_copy_null(void)
{
	BaconLspRegion *copy;

	copy = bacon_lsp_region_copy(NULL);
	g_assert_null(copy);
}

static void
test_region_free_null(void)
{
	/* Should not crash */
	bacon_lsp_region_free(NULL);
}

static void
test_region_null_text(void)
{
	BaconLspRegion *r;

	r = bacon_lsp_region_new(BACON_LSP_LANG_SHELL, 0, 0, 0, 0,
	                         NULL, 0);
	g_assert_nonnull(r);
	g_assert_null(r->text);
	bacon_lsp_region_free(r);
}

static void
test_region_gtype(void)
{
	GType t;

	t = bacon_lsp_region_get_type();
	g_assert_cmpuint(t, !=, G_TYPE_INVALID);
}

/* ------------------------------------------------------------------ */
/* BaconLspDiagnostic tests                                            */
/* ------------------------------------------------------------------ */

static void
test_diagnostic_new(void)
{
	BaconLspDiagnostic *d;

	d = bacon_lsp_diagnostic_new(5, 10, 5, 20, 1,
	                              "undeclared variable",
	                              "E001", "bacon-lsp");
	g_assert_nonnull(d);
	g_assert_cmpuint(d->start_line, ==, 5);
	g_assert_cmpuint(d->start_col, ==, 10);
	g_assert_cmpuint(d->end_line, ==, 5);
	g_assert_cmpuint(d->end_col, ==, 20);
	g_assert_cmpint(d->severity, ==, 1);
	g_assert_cmpstr(d->message, ==, "undeclared variable");
	g_assert_cmpstr(d->code, ==, "E001");
	g_assert_cmpstr(d->source, ==, "bacon-lsp");
	bacon_lsp_diagnostic_free(d);
}

static void
test_diagnostic_copy(void)
{
	BaconLspDiagnostic *d;
	BaconLspDiagnostic *copy;

	d = bacon_lsp_diagnostic_new(0, 0, 0, 5, 2,
	                              "warning msg", "W100", "clangd");
	copy = bacon_lsp_diagnostic_copy(d);

	g_assert_nonnull(copy);
	g_assert_true(copy != d);
	g_assert_cmpint(copy->severity, ==, d->severity);
	g_assert_cmpstr(copy->message, ==, d->message);
	g_assert_cmpstr(copy->code, ==, d->code);
	g_assert_cmpstr(copy->source, ==, d->source);

	bacon_lsp_diagnostic_free(d);
	bacon_lsp_diagnostic_free(copy);
}

static void
test_diagnostic_null_fields(void)
{
	BaconLspDiagnostic *d;

	d = bacon_lsp_diagnostic_new(0, 0, 0, 0, 3, NULL, NULL, NULL);
	g_assert_nonnull(d);
	g_assert_null(d->message);
	g_assert_null(d->code);
	g_assert_null(d->source);
	bacon_lsp_diagnostic_free(d);
}

static void
test_diagnostic_free_null(void)
{
	/* Should not crash */
	bacon_lsp_diagnostic_free(NULL);
}

static void
test_diagnostic_gtype(void)
{
	GType t;

	t = bacon_lsp_diagnostic_get_type();
	g_assert_cmpuint(t, !=, G_TYPE_INVALID);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Region */
	g_test_add_func("/lsp/region/new-c", test_region_new);
	g_test_add_func("/lsp/region/new-shell", test_region_new_shell);
	g_test_add_func("/lsp/region/copy", test_region_copy);
	g_test_add_func("/lsp/region/copy-null", test_region_copy_null);
	g_test_add_func("/lsp/region/free-null", test_region_free_null);
	g_test_add_func("/lsp/region/null-text", test_region_null_text);
	g_test_add_func("/lsp/region/gtype", test_region_gtype);

	/* Diagnostic */
	g_test_add_func("/lsp/diagnostic/new", test_diagnostic_new);
	g_test_add_func("/lsp/diagnostic/copy", test_diagnostic_copy);
	g_test_add_func("/lsp/diagnostic/null-fields", test_diagnostic_null_fields);
	g_test_add_func("/lsp/diagnostic/free-null", test_diagnostic_free_null);
	g_test_add_func("/lsp/diagnostic/gtype", test_diagnostic_gtype);

	return g_test_run();
}

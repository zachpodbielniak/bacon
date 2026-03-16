/*
 * test-lsp-document.c - Tests for LSP document store
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <string.h>

#include "../lsp/bacon-lsp-document.h"

/* ------------------------------------------------------------------ */
/* Document lifecycle                                                  */
/* ------------------------------------------------------------------ */

static void
test_document_new(void)
{
	BaconLspDocument *doc;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "echo hello\n", 1);
	g_assert_nonnull(doc);
	g_assert_cmpstr(doc->uri, ==, "file:///test.strip");
	g_assert_cmpstr(doc->text, ==, "echo hello\n");
	g_assert_cmpint(doc->version, ==, 1);
	/* Should have at least one region from analysis */
	g_assert_nonnull(doc->regions);
	g_assert_null(doc->diagnostics);

	bacon_lsp_document_free(doc);
}

static void
test_document_new_null_text(void)
{
	BaconLspDocument *doc;

	doc = bacon_lsp_document_new("file:///empty.strip", NULL, 0);
	g_assert_nonnull(doc);
	g_assert_null(doc->text);
	g_assert_null(doc->regions);

	bacon_lsp_document_free(doc);
}

static void
test_document_free_null(void)
{
	/* Should not crash */
	bacon_lsp_document_free(NULL);
}

/* ------------------------------------------------------------------ */
/* Document update                                                     */
/* ------------------------------------------------------------------ */

static void
test_document_update(void)
{
	BaconLspDocument *doc;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "echo hello\n", 1);

	bacon_lsp_document_update(doc, "int x = 42;\n", 2);
	g_assert_cmpstr(doc->text, ==, "int x = 42;\n");
	g_assert_cmpint(doc->version, ==, 2);
	/* Regions should be re-analyzed */
	g_assert_nonnull(doc->regions);

	bacon_lsp_document_free(doc);
}

static void
test_document_update_multiple(void)
{
	BaconLspDocument *doc;

	doc = bacon_lsp_document_new("file:///test.strip", "echo a\n", 1);
	bacon_lsp_document_update(doc, "echo b\n", 2);
	bacon_lsp_document_update(doc, "int x = 3;\n", 3);

	g_assert_cmpstr(doc->text, ==, "int x = 3;\n");
	g_assert_cmpint(doc->version, ==, 3);

	bacon_lsp_document_free(doc);
}

/* ------------------------------------------------------------------ */
/* Region lookup                                                       */
/* ------------------------------------------------------------------ */

static void
test_region_at_shell(void)
{
	BaconLspDocument *doc;
	BaconLspRegion   *r;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "echo hello\nls -la\n", 1);

	r = bacon_lsp_document_region_at(doc, 0, 0);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_SHELL);

	bacon_lsp_document_free(doc);
}

static void
test_region_at_c(void)
{
	BaconLspDocument *doc;
	BaconLspRegion   *r;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "int x = 42;\n", 1);

	r = bacon_lsp_document_region_at(doc, 0, 4);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_C);

	bacon_lsp_document_free(doc);
}

static void
test_region_at_mixed(void)
{
	BaconLspDocument *doc;
	BaconLspRegion   *r0;
	BaconLspRegion   *r1;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "int x = 42;\necho hello\n", 1);

	r0 = bacon_lsp_document_region_at(doc, 0, 0);
	r1 = bacon_lsp_document_region_at(doc, 1, 0);

	g_assert_nonnull(r0);
	g_assert_nonnull(r1);
	g_assert_cmpint(r0->language, ==, BACON_LSP_LANG_C);
	g_assert_cmpint(r1->language, ==, BACON_LSP_LANG_SHELL);

	bacon_lsp_document_free(doc);
}

static void
test_region_at_out_of_range(void)
{
	BaconLspDocument *doc;
	BaconLspRegion   *r;

	doc = bacon_lsp_document_new("file:///test.strip",
	                             "echo hi\n", 1);

	/* Line way beyond document */
	r = bacon_lsp_document_region_at(doc, 1000, 0);
	g_assert_null(r);

	bacon_lsp_document_free(doc);
}

/* ------------------------------------------------------------------ */
/* Document store                                                      */
/* ------------------------------------------------------------------ */

static void
test_store_lifecycle(void)
{
	GHashTable       *store;
	BaconLspDocument *doc;

	store = bacon_lsp_document_store_new();
	g_assert_nonnull(store);

	/* Open */
	doc = bacon_lsp_document_store_open(store, "file:///a.strip",
	                                     "echo a\n", 1);
	g_assert_nonnull(doc);

	/* Get */
	doc = bacon_lsp_document_store_get(store, "file:///a.strip");
	g_assert_nonnull(doc);
	g_assert_cmpstr(doc->uri, ==, "file:///a.strip");

	/* Get nonexistent */
	doc = bacon_lsp_document_store_get(store, "file:///nonexistent.strip");
	g_assert_null(doc);

	/* Close */
	bacon_lsp_document_store_close(store, "file:///a.strip");
	doc = bacon_lsp_document_store_get(store, "file:///a.strip");
	g_assert_null(doc);

	g_hash_table_destroy(store);
}

static void
test_store_multiple_documents(void)
{
	GHashTable       *store;
	BaconLspDocument *d1;
	BaconLspDocument *d2;

	store = bacon_lsp_document_store_new();

	bacon_lsp_document_store_open(store, "file:///a.strip",
	                               "echo a\n", 1);
	bacon_lsp_document_store_open(store, "file:///b.strip",
	                               "int x = 1;\n", 1);

	d1 = bacon_lsp_document_store_get(store, "file:///a.strip");
	d2 = bacon_lsp_document_store_get(store, "file:///b.strip");

	g_assert_nonnull(d1);
	g_assert_nonnull(d2);
	g_assert_true(d1 != d2);
	g_assert_cmpstr(d1->text, ==, "echo a\n");
	g_assert_cmpstr(d2->text, ==, "int x = 1;\n");

	g_hash_table_destroy(store);
}

static void
test_store_replace_on_reopen(void)
{
	GHashTable       *store;
	BaconLspDocument *doc;

	store = bacon_lsp_document_store_new();

	bacon_lsp_document_store_open(store, "file:///a.strip",
	                               "echo old\n", 1);
	bacon_lsp_document_store_open(store, "file:///a.strip",
	                               "echo new\n", 2);

	doc = bacon_lsp_document_store_get(store, "file:///a.strip");
	g_assert_nonnull(doc);
	g_assert_cmpstr(doc->text, ==, "echo new\n");
	g_assert_cmpint(doc->version, ==, 2);

	g_hash_table_destroy(store);
}

static void
test_store_close_nonexistent(void)
{
	GHashTable *store;

	store = bacon_lsp_document_store_new();

	/* Should not crash */
	bacon_lsp_document_store_close(store, "file:///nonexistent.strip");

	g_hash_table_destroy(store);
}

/* ------------------------------------------------------------------ */
/* Regions are reanalyzed on update                                    */
/* ------------------------------------------------------------------ */

static void
test_regions_reanalyzed_on_update(void)
{
	BaconLspDocument *doc;
	BaconLspRegion   *r;

	/* Start with shell */
	doc = bacon_lsp_document_new("file:///test.strip",
	                             "echo hello\n", 1);
	r = bacon_lsp_document_region_at(doc, 0, 0);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_SHELL);

	/* Update to C */
	bacon_lsp_document_update(doc, "int x = 42;\n", 2);
	r = bacon_lsp_document_region_at(doc, 0, 0);
	g_assert_nonnull(r);
	g_assert_cmpint(r->language, ==, BACON_LSP_LANG_C);

	bacon_lsp_document_free(doc);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Document lifecycle */
	g_test_add_func("/lsp/document/new", test_document_new);
	g_test_add_func("/lsp/document/new-null-text", test_document_new_null_text);
	g_test_add_func("/lsp/document/free-null", test_document_free_null);

	/* Update */
	g_test_add_func("/lsp/document/update", test_document_update);
	g_test_add_func("/lsp/document/update-multiple",
	                test_document_update_multiple);

	/* Region lookup */
	g_test_add_func("/lsp/document/region-at-shell", test_region_at_shell);
	g_test_add_func("/lsp/document/region-at-c", test_region_at_c);
	g_test_add_func("/lsp/document/region-at-mixed", test_region_at_mixed);
	g_test_add_func("/lsp/document/region-at-out-of-range",
	                test_region_at_out_of_range);

	/* Store */
	g_test_add_func("/lsp/store/lifecycle", test_store_lifecycle);
	g_test_add_func("/lsp/store/multiple-documents",
	                test_store_multiple_documents);
	g_test_add_func("/lsp/store/replace-on-reopen",
	                test_store_replace_on_reopen);
	g_test_add_func("/lsp/store/close-nonexistent",
	                test_store_close_nonexistent);

	/* Reanalysis */
	g_test_add_func("/lsp/document/regions-reanalyzed",
	                test_regions_reanalyzed_on_update);

	return g_test_run();
}

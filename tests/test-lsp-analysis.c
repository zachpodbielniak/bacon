/*
 * test-lsp-analysis.c - Tests for bacon-specific LSP analysis
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <json-glib/json-glib.h>
#include <string.h>

#include "../lsp/bacon-lsp-document.h"
#include "../lsp/bacon-lsp-analysis.h"

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static BaconLspDocument *
make_doc(const gchar *text)
{
	return bacon_lsp_document_new("file:///test.strip", text, 1);
}

/*
 * Count the number of items in a CompletionList result.
 * Result format: { "isIncomplete": bool, "items": [ ... ] }
 */
static guint
count_completion_items(JsonNode *result)
{
	JsonObject *obj;
	JsonArray  *items;

	if (result == NULL)
		return 0;
	obj = json_node_get_object(result);
	if (obj == NULL || !json_object_has_member(obj, "items"))
		return 0;
	items = json_object_get_array_member(obj, "items");
	return (guint)json_array_get_length(items);
}

/*
 * Check if a completion item with a given label exists.
 */
static gboolean
has_completion_label(JsonNode *result, const gchar *label)
{
	JsonObject *obj;
	JsonArray  *items;
	guint i;
	guint len;

	if (result == NULL)
		return FALSE;
	obj = json_node_get_object(result);
	if (obj == NULL || !json_object_has_member(obj, "items"))
		return FALSE;
	items = json_object_get_array_member(obj, "items");
	len = json_array_get_length(items);

	for (i = 0; i < len; i++) {
		JsonObject  *item;
		const gchar *item_label;

		item = json_array_get_object_element(items, i);
		item_label = json_object_get_string_member(item, "label");
		if (g_strcmp0(item_label, label) == 0)
			return TRUE;
	}
	return FALSE;
}

/* ------------------------------------------------------------------ */
/* Completion tests                                                    */
/* ------------------------------------------------------------------ */

static void
test_complete_shell_region(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("echo hello\nls -la\n");
	result = bacon_lsp_complete(doc, 0, 0);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_completion_items(result), >, 0);

	/* Shell builtins should be present */
	g_assert_true(has_completion_label(result, "cd"));
	g_assert_true(has_completion_label(result, "export"));
	g_assert_true(has_completion_label(result, "echo"));

	/* Shell keywords should be present */
	g_assert_true(has_completion_label(result, "if"));
	g_assert_true(has_completion_label(result, "for"));
	g_assert_true(has_completion_label(result, "while"));

	/* C keywords should NOT be present in shell region */
	g_assert_false(has_completion_label(result, "g_print"));
	g_assert_false(has_completion_label(result, "sizeof"));

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_complete_c_region(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("int x = 42;\n");
	result = bacon_lsp_complete(doc, 0, 4);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_completion_items(result), >, 0);

	/* C type keywords should be present */
	g_assert_true(has_completion_label(result, "int"));
	g_assert_true(has_completion_label(result, "char"));
	g_assert_true(has_completion_label(result, "gchar"));
	g_assert_true(has_completion_label(result, "gint"));

	/* GLib functions should be present */
	g_assert_true(has_completion_label(result, "g_print"));
	g_assert_true(has_completion_label(result, "g_strdup"));
	g_assert_true(has_completion_label(result, "g_free"));

	/* C control keywords */
	g_assert_true(has_completion_label(result, "return"));
	g_assert_true(has_completion_label(result, "sizeof"));

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_complete_null_doc(void)
{
	JsonNode *result;

	result = bacon_lsp_complete(NULL, 0, 0);
	g_assert_nonnull(result);
	/* Should still return valid but empty CompletionList */
	g_assert_cmpuint(count_completion_items(result), ==, 0);

	json_node_unref(result);
}

/* ------------------------------------------------------------------ */
/* Hover tests                                                         */
/* ------------------------------------------------------------------ */

static void
test_hover_shell_builtin(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;
	JsonObject       *contents;

	doc = make_doc("cd /tmp\n");
	result = bacon_lsp_hover(doc, 0, 1);

	g_assert_nonnull(result);
	contents = json_object_get_object_member(
	    json_node_get_object(result), "contents");
	g_assert_nonnull(contents);
	g_assert_cmpstr(json_object_get_string_member(contents, "kind"),
	                ==, "markdown");

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_hover_glib_function(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("g_print(\"hello\");\n");
	result = bacon_lsp_hover(doc, 0, 3);

	g_assert_nonnull(result);
	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_hover_unknown_word(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("some_random_command arg1\n");
	result = bacon_lsp_hover(doc, 0, 5);

	/* Unknown word should return NULL */
	g_assert_null(result);

	bacon_lsp_document_free(doc);
}

static void
test_hover_null_doc(void)
{
	JsonNode *result;

	result = bacon_lsp_hover(NULL, 0, 0);
	g_assert_null(result);
}

/* ------------------------------------------------------------------ */
/* Document symbol tests                                               */
/* ------------------------------------------------------------------ */

static guint
count_symbols(JsonNode *result)
{
	JsonArray *arr;

	if (result == NULL)
		return 0;
	arr = json_node_get_array(result);
	if (arr == NULL)
		return 0;
	return (guint)json_array_get_length(arr);
}

static const gchar *
symbol_name(JsonNode *result, guint idx)
{
	JsonArray  *arr;
	JsonObject *sym;

	arr = json_node_get_array(result);
	sym = json_array_get_object_element(arr, idx);
	return json_object_get_string_member(sym, "name");
}

static void
test_symbols_c_function(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc(
		"int foo(int x)\n"
		"{\n"
		"    return x + 1;\n"
		"}\n");
	result = bacon_lsp_document_symbols(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_symbols(result), >=, 1);
	g_assert_cmpstr(symbol_name(result, 0), ==, "foo");

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_symbols_shell_function(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("my_func () {\n    echo hi\n}\n");
	result = bacon_lsp_document_symbols(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_symbols(result), >=, 1);
	g_assert_cmpstr(symbol_name(result, 0), ==, "my_func");

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_symbols_shell_function_keyword(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("function hello {\n    echo world\n}\n");
	result = bacon_lsp_document_symbols(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_symbols(result), >=, 1);
	g_assert_cmpstr(symbol_name(result, 0), ==, "hello");

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_symbols_empty_doc(void)
{
	JsonNode *result;

	result = bacon_lsp_document_symbols(NULL);
	g_assert_nonnull(result);
	g_assert_cmpuint(count_symbols(result), ==, 0);

	json_node_unref(result);
}

/* ------------------------------------------------------------------ */
/* Semantic tokens tests                                               */
/* ------------------------------------------------------------------ */

static guint
count_token_data(JsonNode *result)
{
	JsonObject *obj;
	JsonArray  *data;

	if (result == NULL)
		return 0;
	obj = json_node_get_object(result);
	if (obj == NULL || !json_object_has_member(obj, "data"))
		return 0;
	data = json_object_get_array_member(obj, "data");
	return (guint)json_array_get_length(data);
}

static void
test_tokens_c_region(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;
	guint             ndata;

	doc = make_doc("int x = 42;\n");
	result = bacon_lsp_semantic_tokens(doc);

	g_assert_nonnull(result);
	ndata = count_token_data(result);
	/* Each token is 5 ints: deltaLine, deltaCol, len, type, mods */
	g_assert_cmpuint(ndata, >, 0);
	g_assert_cmpuint(ndata % 5, ==, 0);

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_tokens_shell_region(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;
	guint             ndata;

	doc = make_doc("echo hello\n");
	result = bacon_lsp_semantic_tokens(doc);

	g_assert_nonnull(result);
	ndata = count_token_data(result);
	g_assert_cmpuint(ndata, >, 0);
	g_assert_cmpuint(ndata % 5, ==, 0);

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_tokens_empty(void)
{
	JsonNode *result;
	guint     ndata;

	result = bacon_lsp_semantic_tokens(NULL);
	g_assert_nonnull(result);
	ndata = count_token_data(result);
	g_assert_cmpuint(ndata, ==, 0);

	json_node_unref(result);
}

static void
test_tokens_shell_comment(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("# this is a comment\necho hi\n");
	result = bacon_lsp_semantic_tokens(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_token_data(result), >, 0);

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_tokens_c_string(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("gchar *s = \"hello world\";\n");
	result = bacon_lsp_semantic_tokens(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_token_data(result), >, 0);

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

static void
test_tokens_shell_variable(void)
{
	BaconLspDocument *doc;
	JsonNode         *result;

	doc = make_doc("echo $HOME ${PATH}\n");
	result = bacon_lsp_semantic_tokens(doc);

	g_assert_nonnull(result);
	g_assert_cmpuint(count_token_data(result), >, 0);

	json_node_unref(result);
	bacon_lsp_document_free(doc);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Completion */
	g_test_add_func("/lsp/analysis/complete-shell",
	                test_complete_shell_region);
	g_test_add_func("/lsp/analysis/complete-c",
	                test_complete_c_region);
	g_test_add_func("/lsp/analysis/complete-null",
	                test_complete_null_doc);

	/* Hover */
	g_test_add_func("/lsp/analysis/hover-shell-builtin",
	                test_hover_shell_builtin);
	g_test_add_func("/lsp/analysis/hover-glib-function",
	                test_hover_glib_function);
	g_test_add_func("/lsp/analysis/hover-unknown",
	                test_hover_unknown_word);
	g_test_add_func("/lsp/analysis/hover-null",
	                test_hover_null_doc);

	/* Symbols */
	g_test_add_func("/lsp/analysis/symbols-c-function",
	                test_symbols_c_function);
	g_test_add_func("/lsp/analysis/symbols-shell-function",
	                test_symbols_shell_function);
	g_test_add_func("/lsp/analysis/symbols-shell-keyword",
	                test_symbols_shell_function_keyword);
	g_test_add_func("/lsp/analysis/symbols-empty",
	                test_symbols_empty_doc);

	/* Semantic tokens */
	g_test_add_func("/lsp/analysis/tokens-c", test_tokens_c_region);
	g_test_add_func("/lsp/analysis/tokens-shell", test_tokens_shell_region);
	g_test_add_func("/lsp/analysis/tokens-empty", test_tokens_empty);
	g_test_add_func("/lsp/analysis/tokens-comment",
	                test_tokens_shell_comment);
	g_test_add_func("/lsp/analysis/tokens-c-string",
	                test_tokens_c_string);
	g_test_add_func("/lsp/analysis/tokens-shell-variable",
	                test_tokens_shell_variable);

	return g_test_run();
}

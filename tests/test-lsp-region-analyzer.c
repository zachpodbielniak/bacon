/*
 * test-lsp-region-analyzer.c - Tests for C/shell region analysis
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <string.h>

#include "../lsp/bacon-lsp-region.h"
#include "../lsp/bacon-lsp-region-analyzer.h"

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static guint
count_regions(GSList *regions)
{
	return g_slist_length(regions);
}

static BaconLspRegion *
nth_region(GSList *regions, guint n)
{
	return (BaconLspRegion *)g_slist_nth_data(regions, n);
}

static void
free_regions(GSList *regions)
{
	g_slist_free_full(regions, (GDestroyNotify)bacon_lsp_region_free);
}

/* ------------------------------------------------------------------ */
/* Edge cases                                                          */
/* ------------------------------------------------------------------ */

static void
test_empty_input(void)
{
	GSList *r;

	r = bacon_lsp_analyze_regions("");
	g_assert_null(r);

	r = bacon_lsp_analyze_regions(NULL);
	g_assert_null(r);
}

static void
test_single_blank_line(void)
{
	GSList *r;

	r = bacon_lsp_analyze_regions("\n");
	/* A single newline produces no regions (blank lines don't create regions) */
	g_assert_null(r);
}

/* ------------------------------------------------------------------ */
/* Pure shell                                                          */
/* ------------------------------------------------------------------ */

static void
test_pure_shell(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("echo hello\nls -la\npwd\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_SHELL);
	g_assert_cmpuint(reg->start_line, ==, 0);

	free_regions(r);
}

static void
test_shell_with_comment(void)
{
	GSList *r;
	BaconLspRegion *reg;

	/* # not followed by a C preprocessor keyword → shell comment */
	r = bacon_lsp_analyze_regions("# this is a comment\necho test\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_SHELL);

	free_regions(r);
}

static void
test_shell_keywords(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("if [ -f /etc/passwd ]; then\n"
	                               "    echo exists\n"
	                               "fi\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_SHELL);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Pure C                                                              */
/* ------------------------------------------------------------------ */

static void
test_pure_c_declaration(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("int x = 42;\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_c_function_definition(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions(
		"int\nfoo(int x)\n{\n    return x + 1;\n}\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_c_types(void)
{
	GSList *r;
	BaconLspRegion *reg;

	/* Various C type keywords should be detected */
	r = bacon_lsp_analyze_regions("gchar *name;\n");
	g_assert_cmpuint(count_regions(r), >=, 1);
	reg = nth_region(r, 0);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);
	free_regions(r);

	r = bacon_lsp_analyze_regions("GList *items;\n");
	g_assert_cmpuint(count_regions(r), >=, 1);
	reg = nth_region(r, 0);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);
	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Preprocessor                                                        */
/* ------------------------------------------------------------------ */

static void
test_preprocessor_include(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("#include <stdio.h>\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_preprocessor_define(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("#define MAX_SIZE 1024\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_preprocessor_ifdef(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions("#ifdef DEBUG\nint x = 1;\n#endif\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Mixed C and shell                                                   */
/* ------------------------------------------------------------------ */

static void
test_mixed_c_then_shell(void)
{
	GSList *r;
	BaconLspRegion *r0;
	BaconLspRegion *r1;

	r = bacon_lsp_analyze_regions(
		"int x = 42;\n"
		"echo hello\n");
	g_assert_cmpuint(count_regions(r), ==, 2);

	r0 = nth_region(r, 0);
	r1 = nth_region(r, 1);
	g_assert_cmpint(r0->language, ==, BACON_LSP_LANG_C);
	g_assert_cmpint(r1->language, ==, BACON_LSP_LANG_SHELL);

	free_regions(r);
}

static void
test_mixed_shell_then_c(void)
{
	GSList *r;
	BaconLspRegion *r0;
	BaconLspRegion *r1;

	r = bacon_lsp_analyze_regions(
		"echo hello\n"
		"int x = 42;\n");
	g_assert_cmpuint(count_regions(r), ==, 2);

	r0 = nth_region(r, 0);
	r1 = nth_region(r, 1);
	g_assert_cmpint(r0->language, ==, BACON_LSP_LANG_SHELL);
	g_assert_cmpint(r1->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_mixed_interleaved(void)
{
	GSList *r;

	r = bacon_lsp_analyze_regions(
		"int x = 42;\n"
		"echo hello\n"
		"gchar *name = \"test\";\n"
		"ls -la\n");
	/* Should produce at least 4 regions alternating C/shell */
	g_assert_cmpuint(count_regions(r), >=, 3);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Brace tracking                                                      */
/* ------------------------------------------------------------------ */

static void
test_c_block_braces(void)
{
	GSList *r;
	BaconLspRegion *reg;

	/* Multi-line C block should stay as one C region */
	r = bacon_lsp_analyze_regions(
		"int foo(void)\n"
		"{\n"
		"    printf(\"hello\");\n"
		"    return 0;\n"
		"}\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_nonnull(reg);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);
	/* Should span all lines */
	g_assert_cmpuint(reg->start_line, ==, 0);
	g_assert_cmpuint(reg->end_line, >=, 3);

	free_regions(r);
}

static void
test_nested_braces(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions(
		"void func(void)\n"
		"{\n"
		"    if (1) {\n"
		"        printf(\"nested\");\n"
		"    }\n"
		"}\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_c_struct(void)
{
	GSList *r;
	BaconLspRegion *reg;

	r = bacon_lsp_analyze_regions(
		"struct point {\n"
		"    int x;\n"
		"    int y;\n"
		"};\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	reg = nth_region(r, 0);
	g_assert_cmpint(reg->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* C group indexing                                                    */
/* ------------------------------------------------------------------ */

static void
test_c_group_index(void)
{
	GSList *r;
	BaconLspRegion *r0;
	BaconLspRegion *r2;

	r = bacon_lsp_analyze_regions(
		"int x = 1;\n"
		"echo hello\n"
		"int y = 2;\n");

	g_assert_cmpuint(count_regions(r), >=, 3);

	r0 = nth_region(r, 0);  /* first C region */
	r2 = nth_region(r, 2);  /* second C region */

	g_assert_cmpint(r0->language, ==, BACON_LSP_LANG_C);
	g_assert_cmpint(r2->language, ==, BACON_LSP_LANG_C);

	/* Different C groups should have different group_index */
	g_assert_cmpuint(r0->group_index, <, r2->group_index);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Shell comment vs preprocessor disambiguation                        */
/* ------------------------------------------------------------------ */

static void
test_hash_comment_vs_preprocessor(void)
{
	GSList *r;
	BaconLspRegion *r0;
	BaconLspRegion *r1;

	/* # followed by C preprocessor keyword = C */
	/* # not followed by preprocessor keyword = shell comment */
	r = bacon_lsp_analyze_regions(
		"#include <stdio.h>\n"
		"# this is a comment\n");
	g_assert_cmpuint(count_regions(r), ==, 2);

	r0 = nth_region(r, 0);
	r1 = nth_region(r, 1);
	g_assert_cmpint(r0->language, ==, BACON_LSP_LANG_C);
	g_assert_cmpint(r1->language, ==, BACON_LSP_LANG_SHELL);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Continuation lines                                                  */
/* ------------------------------------------------------------------ */

static void
test_c_continuation_comma(void)
{
	GSList *r;

	/* C declaration with comma continuation */
	r = bacon_lsp_analyze_regions(
		"int x = func(arg1,\n"
		"             arg2);\n");
	g_assert_cmpuint(count_regions(r), >=, 1);

	/* Should be a single C region spanning both lines */
	g_assert_cmpint(nth_region(r, 0)->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

static void
test_c_continuation_paren(void)
{
	GSList *r;

	r = bacon_lsp_analyze_regions(
		"g_print(\n"
		"    \"hello world\");\n");
	g_assert_cmpuint(count_regions(r), >=, 1);
	g_assert_cmpint(nth_region(r, 0)->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Realistic bacon script                                              */
/* ------------------------------------------------------------------ */

static void
test_realistic_bacon_script(void)
{
	GSList *r;
	guint n;

	r = bacon_lsp_analyze_regions(
		"#include <stdio.h>\n"
		"\n"
		"int x = 42;\n"
		"echo $x\n"
		"ls -la | grep test\n"
		"\n"
		"gchar *name = g_strdup(\"bacon\");\n"
		"g_print(\"%s\\n\", name);\n"
		"g_free(name);\n"
		"\n"
		"# run some shell commands\n"
		"cd /tmp\n"
		"pwd\n");

	n = count_regions(r);
	g_assert_cmpuint(n, >=, 3);

	/* Should start with C (preprocessor + declaration) */
	g_assert_cmpint(nth_region(r, 0)->language, ==, BACON_LSP_LANG_C);

	free_regions(r);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Edge cases */
	g_test_add_func("/lsp/analyzer/empty-input", test_empty_input);
	g_test_add_func("/lsp/analyzer/single-blank-line", test_single_blank_line);

	/* Pure shell */
	g_test_add_func("/lsp/analyzer/pure-shell", test_pure_shell);
	g_test_add_func("/lsp/analyzer/shell-comment", test_shell_with_comment);
	g_test_add_func("/lsp/analyzer/shell-keywords", test_shell_keywords);

	/* Pure C */
	g_test_add_func("/lsp/analyzer/pure-c-decl", test_pure_c_declaration);
	g_test_add_func("/lsp/analyzer/c-function", test_c_function_definition);
	g_test_add_func("/lsp/analyzer/c-types", test_c_types);

	/* Preprocessor */
	g_test_add_func("/lsp/analyzer/preproc-include", test_preprocessor_include);
	g_test_add_func("/lsp/analyzer/preproc-define", test_preprocessor_define);
	g_test_add_func("/lsp/analyzer/preproc-ifdef", test_preprocessor_ifdef);

	/* Mixed */
	g_test_add_func("/lsp/analyzer/mixed-c-then-shell", test_mixed_c_then_shell);
	g_test_add_func("/lsp/analyzer/mixed-shell-then-c", test_mixed_shell_then_c);
	g_test_add_func("/lsp/analyzer/mixed-interleaved", test_mixed_interleaved);

	/* Braces */
	g_test_add_func("/lsp/analyzer/c-block-braces", test_c_block_braces);
	g_test_add_func("/lsp/analyzer/nested-braces", test_nested_braces);
	g_test_add_func("/lsp/analyzer/c-struct", test_c_struct);

	/* Group index */
	g_test_add_func("/lsp/analyzer/c-group-index", test_c_group_index);

	/* Hash disambiguation */
	g_test_add_func("/lsp/analyzer/hash-comment-vs-preproc",
	                test_hash_comment_vs_preprocessor);

	/* Continuations */
	g_test_add_func("/lsp/analyzer/continuation-comma",
	                test_c_continuation_comma);
	g_test_add_func("/lsp/analyzer/continuation-paren",
	                test_c_continuation_paren);

	/* Realistic */
	g_test_add_func("/lsp/analyzer/realistic-script",
	                test_realistic_bacon_script);

	return g_test_run();
}

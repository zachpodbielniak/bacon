/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-structured-data.c - Tests for BaconStructuredData boxed type */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <json-glib/json-glib.h>
#include <string.h>

#include "../src/bacon-types.h"
#include "../src/boxed/bacon-structured-data.h"

/* ── helper: build test data ──────────────────────────────────────── */

static BaconStructuredData *
make_test_data(void)
{
	GVariantBuilder top;
	GVariantBuilder row;

	g_variant_builder_init(&top, G_VARIANT_TYPE("aa{sv}"));

	/* row 0: alice, 30, engineer */
	g_variant_builder_init(&row, G_VARIANT_TYPE("a{sv}"));
	g_variant_builder_add(&row, "{sv}", "name",
	                      g_variant_new_string("alice"));
	g_variant_builder_add(&row, "{sv}", "age",
	                      g_variant_new_int64(30));
	g_variant_builder_add(&row, "{sv}", "role",
	                      g_variant_new_string("engineer"));
	g_variant_builder_add(&top, "a{sv}", &row);

	/* row 1: bob, 25, designer */
	g_variant_builder_init(&row, G_VARIANT_TYPE("a{sv}"));
	g_variant_builder_add(&row, "{sv}", "name",
	                      g_variant_new_string("bob"));
	g_variant_builder_add(&row, "{sv}", "age",
	                      g_variant_new_int64(25));
	g_variant_builder_add(&row, "{sv}", "role",
	                      g_variant_new_string("designer"));
	g_variant_builder_add(&top, "a{sv}", &row);

	/* row 2: carol, 35, engineer */
	g_variant_builder_init(&row, G_VARIANT_TYPE("a{sv}"));
	g_variant_builder_add(&row, "{sv}", "name",
	                      g_variant_new_string("carol"));
	g_variant_builder_add(&row, "{sv}", "age",
	                      g_variant_new_int64(35));
	g_variant_builder_add(&row, "{sv}", "role",
	                      g_variant_new_string("engineer"));
	g_variant_builder_add(&top, "a{sv}", &row);

	/* row 3: dave, 28, manager */
	g_variant_builder_init(&row, G_VARIANT_TYPE("a{sv}"));
	g_variant_builder_add(&row, "{sv}", "name",
	                      g_variant_new_string("dave"));
	g_variant_builder_add(&row, "{sv}", "age",
	                      g_variant_new_int64(28));
	g_variant_builder_add(&row, "{sv}", "role",
	                      g_variant_new_string("manager"));
	g_variant_builder_add(&top, "a{sv}", &row);

	return bacon_structured_data_new(g_variant_builder_end(&top));
}

/* ── test: construction ───────────────────────────────────────────── */

static void
test_structured_data_new(void)
{
	BaconStructuredData *sd;

	sd = make_test_data();
	g_assert_nonnull(sd);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(sd), ==, 4);

	bacon_structured_data_free(sd);
}

static void
test_structured_data_empty(void)
{
	BaconStructuredData *sd;

	sd = bacon_structured_data_new_empty();
	g_assert_nonnull(sd);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(sd), ==, 0);

	bacon_structured_data_free(sd);
}

/* ── test: copy ───────────────────────────────────────────────────── */

static void
test_structured_data_copy(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *copy;

	sd = make_test_data();
	copy = bacon_structured_data_copy(sd);

	g_assert_nonnull(copy);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(copy), ==, 4);
	g_assert_true(sd != copy);

	bacon_structured_data_free(sd);
	bacon_structured_data_free(copy);
}

/* ── test: columns ────────────────────────────────────────────────── */

static void
test_structured_data_columns(void)
{
	BaconStructuredData *sd;
	const gchar * const *cols;
	gboolean has_name = FALSE;
	gboolean has_age = FALSE;
	gboolean has_role = FALSE;
	guint i;

	sd = make_test_data();
	cols = bacon_structured_data_get_columns(sd);
	g_assert_nonnull(cols);

	for (i = 0; cols[i] != NULL; i++)
	{
		if (strcmp(cols[i], "name") == 0) has_name = TRUE;
		if (strcmp(cols[i], "age") == 0)  has_age = TRUE;
		if (strcmp(cols[i], "role") == 0) has_role = TRUE;
	}

	g_assert_true(has_name);
	g_assert_true(has_age);
	g_assert_true(has_role);
	g_assert_cmpuint(i, ==, 3);

	bacon_structured_data_free(sd);
}

/* ── test: get_value ──────────────────────────────────────────────── */

static void
test_structured_data_get_value(void)
{
	BaconStructuredData *sd;
	GVariant *val;

	sd = make_test_data();

	/* row 0, name = "alice" */
	val = bacon_structured_data_get_value(sd, 0, "name");
	g_assert_nonnull(val);
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "alice");
	g_variant_unref(val);

	/* row 1, age = 25 */
	val = bacon_structured_data_get_value(sd, 1, "age");
	g_assert_nonnull(val);
	g_assert_cmpint(g_variant_get_int64(val), ==, 25);
	g_variant_unref(val);

	/* nonexistent column */
	val = bacon_structured_data_get_value(sd, 0, "nonexistent");
	g_assert_null(val);

	/* out of range row */
	val = bacon_structured_data_get_value(sd, 99, "name");
	g_assert_null(val);

	bacon_structured_data_free(sd);
}

/* ── test: filter ─────────────────────────────────────────────────── */

static void
test_structured_data_filter_string_eq(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;
	GVariant *val;

	sd = make_test_data();
	filtered = bacon_structured_data_filter(sd, "role", "==", "engineer");

	g_assert_nonnull(filtered);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 2);

	val = bacon_structured_data_get_value(filtered, 0, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "alice");
	g_variant_unref(val);

	val = bacon_structured_data_get_value(filtered, 1, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "carol");
	g_variant_unref(val);

	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_filter_numeric_gt(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;

	sd = make_test_data();
	filtered = bacon_structured_data_filter(sd, "age", ">", "28");

	g_assert_nonnull(filtered);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 2);

	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_filter_ne(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;

	sd = make_test_data();
	filtered = bacon_structured_data_filter(sd, "role", "!=", "engineer");

	g_assert_nonnull(filtered);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 2);

	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_filter_regex(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;

	sd = make_test_data();
	filtered = bacon_structured_data_filter(sd, "name", "=~", "^[ac]");

	g_assert_nonnull(filtered);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 2);

	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_filter_empty_result(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;

	sd = make_test_data();
	filtered = bacon_structured_data_filter(sd, "role", "==", "ceo");

	g_assert_nonnull(filtered);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 0);

	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

/* ── test: select ─────────────────────────────────────────────────── */

static void
test_structured_data_select(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *projected;
	const gchar *cols[] = { "name", "age", NULL };
	const gchar * const *result_cols;
	GVariant *val;

	sd = make_test_data();
	projected = bacon_structured_data_select(sd, cols);

	g_assert_nonnull(projected);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(projected), ==, 4);

	result_cols = bacon_structured_data_get_columns(projected);
	g_assert_cmpuint(g_strv_length((gchar **)result_cols), ==, 2);

	/* role column should be gone */
	val = bacon_structured_data_get_value(projected, 0, "role");
	g_assert_null(val);

	/* name should still be there */
	val = bacon_structured_data_get_value(projected, 0, "name");
	g_assert_nonnull(val);
	g_variant_unref(val);

	bacon_structured_data_free(projected);
	bacon_structured_data_free(sd);
}

/* ── test: sort ───────────────────────────────────────────────────── */

static void
test_structured_data_sort_ascending(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *sorted;
	GVariant *val;

	sd = make_test_data();
	sorted = bacon_structured_data_sort(sd, "age", FALSE);

	g_assert_nonnull(sorted);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(sorted), ==, 4);

	/* first row should be bob (age 25) */
	val = bacon_structured_data_get_value(sorted, 0, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "bob");
	g_variant_unref(val);

	/* last row should be carol (age 35) */
	val = bacon_structured_data_get_value(sorted, 3, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "carol");
	g_variant_unref(val);

	bacon_structured_data_free(sorted);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_sort_descending(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *sorted;
	GVariant *val;

	sd = make_test_data();
	sorted = bacon_structured_data_sort(sd, "age", TRUE);

	g_assert_nonnull(sorted);

	/* first row should be carol (age 35) */
	val = bacon_structured_data_get_value(sorted, 0, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "carol");
	g_variant_unref(val);

	bacon_structured_data_free(sorted);
	bacon_structured_data_free(sd);
}

/* ── test: JSON round-trip ────────────────────────────────────────── */

static void
test_structured_data_json_roundtrip(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *parsed;
	gchar *json;
	GError *error = NULL;
	GVariant *val;

	sd = make_test_data();
	json = bacon_structured_data_to_json(sd, FALSE);
	g_assert_nonnull(json);

	parsed = bacon_structured_data_from_json(json, &error);
	g_assert_no_error(error);
	g_assert_nonnull(parsed);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(parsed), ==, 4);

	val = bacon_structured_data_get_value(parsed, 0, "name");
	g_assert_nonnull(val);
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "alice");
	g_variant_unref(val);

	g_free(json);
	bacon_structured_data_free(parsed);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_from_json_invalid(void)
{
	BaconStructuredData *sd;
	GError *error = NULL;

	sd = bacon_structured_data_from_json("not json", &error);
	g_assert_null(sd);
	g_assert_nonnull(error);
	g_clear_error(&error);
}

static void
test_structured_data_from_json_not_array(void)
{
	BaconStructuredData *sd;
	GError *error = NULL;

	sd = bacon_structured_data_from_json("{\"foo\": 1}", &error);
	g_assert_null(sd);
	g_assert_nonnull(error);
	g_clear_error(&error);
}

/* ── test: table rendering ────────────────────────────────────────── */

static void
test_structured_data_to_table(void)
{
	BaconStructuredData *sd;
	gchar *table;

	sd = make_test_data();
	table = bacon_structured_data_to_table(sd, TRUE);

	g_assert_nonnull(table);
	/* should contain header */
	g_assert_true(strstr(table, "name") != NULL);
	g_assert_true(strstr(table, "age") != NULL);
	g_assert_true(strstr(table, "role") != NULL);
	/* should contain data */
	g_assert_true(strstr(table, "alice") != NULL);
	g_assert_true(strstr(table, "bob") != NULL);
	/* should contain separator line (dashes) */
	g_assert_true(strstr(table, "---") != NULL);

	g_free(table);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_to_table_no_header(void)
{
	BaconStructuredData *sd;
	gchar *table;

	sd = make_test_data();
	table = bacon_structured_data_to_table(sd, FALSE);

	g_assert_nonnull(table);
	/* should NOT contain separator line */
	g_assert_null(strstr(table, "---"));
	/* should still contain data */
	g_assert_true(strstr(table, "alice") != NULL);

	g_free(table);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_empty_table(void)
{
	BaconStructuredData *sd;
	gchar *table;

	sd = bacon_structured_data_new_empty();
	table = bacon_structured_data_to_table(sd, TRUE);

	g_assert_nonnull(table);

	g_free(table);
	bacon_structured_data_free(sd);
}

/* ── test: serialization round-trip ───────────────────────────────── */

static void
test_structured_data_serialize_roundtrip(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *deserialized;
	guint8 *buf;
	gsize buf_len;
	GError *error = NULL;
	GVariant *val;

	sd = make_test_data();
	buf = bacon_structured_data_serialize(sd, &buf_len);
	g_assert_nonnull(buf);
	g_assert_cmpuint(buf_len, >, 8); /* at least header */

	deserialized = bacon_structured_data_deserialize(buf, buf_len, &error);
	g_assert_no_error(error);
	g_assert_nonnull(deserialized);
	g_assert_cmpuint(bacon_structured_data_get_n_rows(deserialized), ==, 4);

	val = bacon_structured_data_get_value(deserialized, 2, "name");
	g_assert_nonnull(val);
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "carol");
	g_variant_unref(val);

	g_free(buf);
	bacon_structured_data_free(deserialized);
	bacon_structured_data_free(sd);
}

static void
test_structured_data_deserialize_invalid(void)
{
	BaconStructuredData *sd;
	GError *error = NULL;
	guint8 junk[] = { 0x00, 0x01, 0x02, 0x03 };

	sd = bacon_structured_data_deserialize(junk, 4, &error);
	g_assert_null(sd);
	g_assert_nonnull(error);
	g_clear_error(&error);
}

/* ── test: chained operations ─────────────────────────────────────── */

static void
test_structured_data_chain_filter_sort_select(void)
{
	BaconStructuredData *sd;
	BaconStructuredData *filtered;
	BaconStructuredData *sorted;
	BaconStructuredData *projected;
	const gchar *cols[] = { "name", NULL };
	GVariant *val;

	sd = make_test_data();

	/* filter engineers, sort by age, select name */
	filtered = bacon_structured_data_filter(sd, "role", "==", "engineer");
	g_assert_cmpuint(bacon_structured_data_get_n_rows(filtered), ==, 2);

	sorted = bacon_structured_data_sort(filtered, "age", FALSE);
	projected = bacon_structured_data_select(sorted, cols);

	g_assert_cmpuint(bacon_structured_data_get_n_rows(projected), ==, 2);

	/* first should be alice (age 30), then carol (age 35) */
	val = bacon_structured_data_get_value(projected, 0, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "alice");
	g_variant_unref(val);

	val = bacon_structured_data_get_value(projected, 1, "name");
	g_assert_cmpstr(g_variant_get_string(val, NULL), ==, "carol");
	g_variant_unref(val);

	bacon_structured_data_free(projected);
	bacon_structured_data_free(sorted);
	bacon_structured_data_free(filtered);
	bacon_structured_data_free(sd);
}

/* ── test: GType registration ─────────────────────────────────────── */

static void
test_structured_data_gtype(void)
{
	GType type;

	type = bacon_structured_data_get_type();
	g_assert_true(type != G_TYPE_INVALID);
	g_assert_cmpstr(g_type_name(type), ==, "BaconStructuredData");
}

/* ── main ─────────────────────────────────────────────────────────── */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* construction */
	g_test_add_func("/structured-data/new", test_structured_data_new);
	g_test_add_func("/structured-data/empty", test_structured_data_empty);
	g_test_add_func("/structured-data/copy", test_structured_data_copy);
	g_test_add_func("/structured-data/gtype", test_structured_data_gtype);

	/* accessors */
	g_test_add_func("/structured-data/columns", test_structured_data_columns);
	g_test_add_func("/structured-data/get-value", test_structured_data_get_value);

	/* filter */
	g_test_add_func("/structured-data/filter/string-eq", test_structured_data_filter_string_eq);
	g_test_add_func("/structured-data/filter/numeric-gt", test_structured_data_filter_numeric_gt);
	g_test_add_func("/structured-data/filter/ne", test_structured_data_filter_ne);
	g_test_add_func("/structured-data/filter/regex", test_structured_data_filter_regex);
	g_test_add_func("/structured-data/filter/empty-result", test_structured_data_filter_empty_result);

	/* select */
	g_test_add_func("/structured-data/select", test_structured_data_select);

	/* sort */
	g_test_add_func("/structured-data/sort/ascending", test_structured_data_sort_ascending);
	g_test_add_func("/structured-data/sort/descending", test_structured_data_sort_descending);

	/* JSON */
	g_test_add_func("/structured-data/json/roundtrip", test_structured_data_json_roundtrip);
	g_test_add_func("/structured-data/json/invalid", test_structured_data_from_json_invalid);
	g_test_add_func("/structured-data/json/not-array", test_structured_data_from_json_not_array);

	/* table */
	g_test_add_func("/structured-data/table/with-header", test_structured_data_to_table);
	g_test_add_func("/structured-data/table/no-header", test_structured_data_to_table_no_header);
	g_test_add_func("/structured-data/table/empty", test_structured_data_empty_table);

	/* serialization */
	g_test_add_func("/structured-data/serialize/roundtrip", test_structured_data_serialize_roundtrip);
	g_test_add_func("/structured-data/serialize/invalid", test_structured_data_deserialize_invalid);

	/* chained */
	g_test_add_func("/structured-data/chain/filter-sort-select", test_structured_data_chain_filter_sort_select);

	return g_test_run();
}

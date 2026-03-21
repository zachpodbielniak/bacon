/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-structured-data.c - Structured pipeline data implementation
 *
 * Wraps GVariant aa{sv} for typed pipelines. Provides filtering,
 * projection, sorting, JSON serialization, and table rendering.
 */

#define BACON_COMPILATION
#include "bacon-structured-data.h"

#include <json-glib/json-glib.h>
#include <string.h>
#include <stdlib.h>

/**
 * SECTION:bacon-structured-data
 * @title: BaconStructuredData
 * @short_description: Typed pipeline data
 *
 * #BaconStructuredData wraps a `GVariant` of type `aa{sv}` (array of
 * dictionaries) for use in structured pipelines. Each dictionary is a
 * row; each key-value pair is a named column.
 */

G_DEFINE_BOXED_TYPE(BaconStructuredData, bacon_structured_data,
                    bacon_structured_data_copy, bacon_structured_data_free)

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * extract_columns:
 *
 * Scans all rows and collects unique column names in order of
 * first appearance.
 */
static gchar **
extract_columns(GVariant *data)
{
	GPtrArray *cols;
	GHashTable *seen;
	GVariantIter row_iter;
	GVariant *row;

	cols = g_ptr_array_new();
	seen = g_hash_table_new(g_str_hash, g_str_equal);

	g_variant_iter_init(&row_iter, data);
	while ((row = g_variant_iter_next_value(&row_iter)) != NULL)
	{
		GVariantIter dict_iter;
		const gchar *key;
		GVariant *val;

		g_variant_iter_init(&dict_iter, row);
		while (g_variant_iter_next(&dict_iter, "{&sv}", &key, &val))
		{
			if (!g_hash_table_contains(seen, key))
			{
				gchar *dup = g_strdup(key);
				g_hash_table_add(seen, dup);
				g_ptr_array_add(cols, dup);
			}
			g_variant_unref(val);
		}
		g_variant_unref(row);
	}

	g_hash_table_destroy(seen);
	g_ptr_array_add(cols, NULL);

	return (gchar **)g_ptr_array_free(cols, FALSE);
}

/*
 * variant_value_to_string:
 *
 * Converts a GVariant value to a display string.
 */
static gchar *
variant_value_to_string(GVariant *val)
{
	const GVariantType *type;

	if (val == NULL)
		return g_strdup("");

	type = g_variant_get_type(val);

	if (g_variant_type_equal(type, G_VARIANT_TYPE_STRING))
		return g_strdup(g_variant_get_string(val, NULL));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_INT32))
		return g_strdup_printf("%d", g_variant_get_int32(val));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_INT64))
		return g_strdup_printf("%" G_GINT64_FORMAT, g_variant_get_int64(val));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_UINT32))
		return g_strdup_printf("%u", g_variant_get_uint32(val));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_UINT64))
		return g_strdup_printf("%" G_GUINT64_FORMAT, g_variant_get_uint64(val));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_DOUBLE))
		return g_strdup_printf("%.6g", g_variant_get_double(val));
	if (g_variant_type_equal(type, G_VARIANT_TYPE_BOOLEAN))
		return g_strdup(g_variant_get_boolean(val) ? "true" : "false");

	return g_variant_print(val, FALSE);
}

/*
 * compare_variant_to_string:
 *
 * Compares a GVariant value against a string representation using
 * the given operator.
 */
static gboolean
compare_variant_to_string(GVariant *val, const gchar *op, const gchar *target)
{
	gchar *str_val;
	gboolean result = FALSE;
	gint cmp;

	if (val == NULL)
		return FALSE;

	/* numeric comparison for numeric types */
	if (g_variant_is_of_type(val, G_VARIANT_TYPE_INT32) ||
	    g_variant_is_of_type(val, G_VARIANT_TYPE_INT64) ||
	    g_variant_is_of_type(val, G_VARIANT_TYPE_UINT32) ||
	    g_variant_is_of_type(val, G_VARIANT_TYPE_UINT64) ||
	    g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE))
	{
		gdouble a, b;
		gchar *end;

		if (g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE))
			a = g_variant_get_double(val);
		else if (g_variant_is_of_type(val, G_VARIANT_TYPE_INT64))
			a = (gdouble)g_variant_get_int64(val);
		else if (g_variant_is_of_type(val, G_VARIANT_TYPE_UINT64))
			a = (gdouble)g_variant_get_uint64(val);
		else if (g_variant_is_of_type(val, G_VARIANT_TYPE_INT32))
			a = (gdouble)g_variant_get_int32(val);
		else
			a = (gdouble)g_variant_get_uint32(val);

		b = g_ascii_strtod(target, &end);
		if (end != target && *end == '\0')
		{
			if (strcmp(op, "==") == 0 || strcmp(op, "=") == 0)
				return a == b;
			if (strcmp(op, "!=") == 0)
				return a != b;
			if (strcmp(op, ">") == 0)
				return a > b;
			if (strcmp(op, "<") == 0)
				return a < b;
			if (strcmp(op, ">=") == 0)
				return a >= b;
			if (strcmp(op, "<=") == 0)
				return a <= b;
		}
	}

	/* regex match */
	if (strcmp(op, "=~") == 0)
	{
		GRegex *re;

		str_val = variant_value_to_string(val);
		re = g_regex_new(target, 0, 0, NULL);
		if (re != NULL)
		{
			result = g_regex_match(re, str_val, 0, NULL);
			g_regex_unref(re);
		}
		g_free(str_val);
		return result;
	}

	/* string comparison fallback */
	str_val = variant_value_to_string(val);
	cmp = strcmp(str_val, target);
	g_free(str_val);

	if (strcmp(op, "==") == 0 || strcmp(op, "=") == 0)
		return cmp == 0;
	if (strcmp(op, "!=") == 0)
		return cmp != 0;
	if (strcmp(op, ">") == 0)
		return cmp > 0;
	if (strcmp(op, "<") == 0)
		return cmp < 0;
	if (strcmp(op, ">=") == 0)
		return cmp >= 0;
	if (strcmp(op, "<=") == 0)
		return cmp <= 0;

	return FALSE;
}

/* ── constructors ──────────────────────────────────────────────────── */

BaconStructuredData *
bacon_structured_data_new(GVariant *data)
{
	BaconStructuredData *sd;

	g_return_val_if_fail(data != NULL, NULL);
	g_return_val_if_fail(g_variant_is_of_type(data,
		G_VARIANT_TYPE("aa{sv}")), NULL);

	sd = g_slice_new0(BaconStructuredData);
	sd->data = g_variant_ref_sink(data);
	sd->n_rows = (guint)g_variant_n_children(data);
	sd->columns = extract_columns(data);

	return sd;
}

BaconStructuredData *
bacon_structured_data_new_empty(void)
{
	GVariantBuilder builder;

	g_variant_builder_init(&builder, G_VARIANT_TYPE("aa{sv}"));
	return bacon_structured_data_new(g_variant_builder_end(&builder));
}

BaconStructuredData *
bacon_structured_data_copy(const BaconStructuredData *sd)
{
	g_return_val_if_fail(sd != NULL, NULL);

	return bacon_structured_data_new(sd->data);
}

void
bacon_structured_data_free(BaconStructuredData *sd)
{
	if (sd == NULL)
		return;

	g_variant_unref(sd->data);
	g_strfreev(sd->columns);
	g_slice_free(BaconStructuredData, sd);
}

/* ── accessors ─────────────────────────────────────────────────────── */

GVariant *
bacon_structured_data_get_variant(const BaconStructuredData *sd)
{
	g_return_val_if_fail(sd != NULL, NULL);
	return sd->data;
}

guint
bacon_structured_data_get_n_rows(const BaconStructuredData *sd)
{
	g_return_val_if_fail(sd != NULL, 0);
	return sd->n_rows;
}

const gchar * const *
bacon_structured_data_get_columns(const BaconStructuredData *sd)
{
	g_return_val_if_fail(sd != NULL, NULL);
	return (const gchar * const *)sd->columns;
}

GVariant *
bacon_structured_data_get_row(const BaconStructuredData *sd,
                               guint                      index)
{
	g_return_val_if_fail(sd != NULL, NULL);

	if (index >= sd->n_rows)
		return NULL;

	return g_variant_get_child_value(sd->data, index);
}

GVariant *
bacon_structured_data_get_value(const BaconStructuredData *sd,
                                 guint                      row,
                                 const gchar               *column)
{
	GVariant *row_var;
	GVariant *val;

	g_return_val_if_fail(sd != NULL, NULL);
	g_return_val_if_fail(column != NULL, NULL);

	row_var = bacon_structured_data_get_row(sd, row);
	if (row_var == NULL)
		return NULL;

	val = g_variant_lookup_value(row_var, column, NULL);
	g_variant_unref(row_var);
	return val;
}

/* ── rendering ─────────────────────────────────────────────────────── */

gchar *
bacon_structured_data_to_table(const BaconStructuredData *sd,
                                gboolean                   show_header)
{
	GString *out;
	guint n_cols;
	guint *widths;
	guint i, j;
	gchar ***cells;

	g_return_val_if_fail(sd != NULL, g_strdup(""));

	if (sd->columns == NULL || sd->columns[0] == NULL)
		return g_strdup("(empty)\n");

	/* count columns */
	for (n_cols = 0; sd->columns[n_cols] != NULL; n_cols++)
		;

	/* compute column widths */
	widths = g_new0(guint, n_cols);
	for (i = 0; i < n_cols; i++)
		widths[i] = (guint)strlen(sd->columns[i]);

	/* pre-render all cells */
	cells = g_new0(gchar **, sd->n_rows);
	for (i = 0; i < sd->n_rows; i++)
	{
		cells[i] = g_new0(gchar *, n_cols);
		for (j = 0; j < n_cols; j++)
		{
			GVariant *val = bacon_structured_data_get_value(sd, i, sd->columns[j]);
			cells[i][j] = variant_value_to_string(val);
			if (val != NULL)
				g_variant_unref(val);

			if ((guint)strlen(cells[i][j]) > widths[j])
				widths[j] = (guint)strlen(cells[i][j]);
		}
	}

	/* render */
	out = g_string_new(NULL);

	if (show_header)
	{
		for (j = 0; j < n_cols; j++)
		{
			if (j > 0)
				g_string_append(out, "  ");
			g_string_append_printf(out, "%-*s", (gint)widths[j], sd->columns[j]);
		}
		g_string_append_c(out, '\n');

		for (j = 0; j < n_cols; j++)
		{
			guint k;
			if (j > 0)
				g_string_append(out, "  ");
			for (k = 0; k < widths[j]; k++)
				g_string_append_c(out, '-');
		}
		g_string_append_c(out, '\n');
	}

	for (i = 0; i < sd->n_rows; i++)
	{
		for (j = 0; j < n_cols; j++)
		{
			if (j > 0)
				g_string_append(out, "  ");
			g_string_append_printf(out, "%-*s", (gint)widths[j], cells[i][j]);
		}
		g_string_append_c(out, '\n');
	}

	/* cleanup */
	for (i = 0; i < sd->n_rows; i++)
	{
		for (j = 0; j < n_cols; j++)
			g_free(cells[i][j]);
		g_free(cells[i]);
	}
	g_free(cells);
	g_free(widths);

	return g_string_free(out, FALSE);
}

gchar *
bacon_structured_data_to_json(const BaconStructuredData *sd,
                               gboolean                   pretty)
{
	JsonGenerator *gen;
	JsonNode *root;
	JsonArray *arr;
	gchar *result;
	guint i, j;
	guint n_cols;

	g_return_val_if_fail(sd != NULL, g_strdup("[]"));

	if (sd->columns == NULL || sd->columns[0] == NULL)
		return g_strdup("[]");

	for (n_cols = 0; sd->columns[n_cols] != NULL; n_cols++)
		;

	arr = json_array_new();

	for (i = 0; i < sd->n_rows; i++)
	{
		JsonObject *obj = json_object_new();

		for (j = 0; j < n_cols; j++)
		{
			GVariant *val = bacon_structured_data_get_value(sd, i, sd->columns[j]);

			if (val != NULL)
			{
				const GVariantType *type = g_variant_get_type(val);

				if (g_variant_type_equal(type, G_VARIANT_TYPE_STRING))
					json_object_set_string_member(obj, sd->columns[j],
						g_variant_get_string(val, NULL));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_INT32))
					json_object_set_int_member(obj, sd->columns[j],
						g_variant_get_int32(val));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_INT64))
					json_object_set_int_member(obj, sd->columns[j],
						g_variant_get_int64(val));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_UINT32))
					json_object_set_int_member(obj, sd->columns[j],
						(gint64)g_variant_get_uint32(val));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_UINT64))
					json_object_set_int_member(obj, sd->columns[j],
						(gint64)g_variant_get_uint64(val));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_DOUBLE))
					json_object_set_double_member(obj, sd->columns[j],
						g_variant_get_double(val));
				else if (g_variant_type_equal(type, G_VARIANT_TYPE_BOOLEAN))
					json_object_set_boolean_member(obj, sd->columns[j],
						g_variant_get_boolean(val));
				else
				{
					gchar *s = g_variant_print(val, FALSE);
					json_object_set_string_member(obj, sd->columns[j], s);
					g_free(s);
				}

				g_variant_unref(val);
			}
			else
			{
				json_object_set_null_member(obj, sd->columns[j]);
			}
		}

		json_array_add_object_element(arr, obj);
	}

	root = json_node_new(JSON_NODE_ARRAY);
	json_node_set_array(root, arr);
	json_array_unref(arr);

	gen = json_generator_new();
	json_generator_set_pretty(gen, pretty);
	json_generator_set_indent(gen, 2);
	json_generator_set_root(gen, root);

	result = json_generator_to_data(gen, NULL);

	g_object_unref(gen);
	json_node_unref(root);

	return result;
}

BaconStructuredData *
bacon_structured_data_from_json(const gchar  *json,
                                 GError      **error)
{
	JsonParser *parser;
	JsonNode *root;
	JsonArray *arr;
	GVariantBuilder top_builder;
	guint i;
	guint len;

	g_return_val_if_fail(json != NULL, NULL);

	parser = json_parser_new();

	if (!json_parser_load_from_data(parser, json, -1, error))
	{
		g_object_unref(parser);
		return NULL;
	}

	root = json_parser_get_root(parser);

	if (!JSON_NODE_HOLDS_ARRAY(root))
	{
		g_set_error(error, BACON_ERROR, BACON_ERROR_PARSE,
		            "from-json: expected JSON array, got %s",
		            json_node_type_name(root));
		g_object_unref(parser);
		return NULL;
	}

	arr = json_node_get_array(root);
	len = json_array_get_length(arr);

	g_variant_builder_init(&top_builder, G_VARIANT_TYPE("aa{sv}"));

	for (i = 0; i < len; i++)
	{
		JsonNode *elem = json_array_get_element(arr, i);
		JsonObject *obj;
		GVariantBuilder row_builder;
		GList *members;
		GList *l;

		if (!JSON_NODE_HOLDS_OBJECT(elem))
			continue;

		obj = json_node_get_object(elem);
		g_variant_builder_init(&row_builder, G_VARIANT_TYPE("a{sv}"));

		members = json_object_get_members(obj);
		for (l = members; l != NULL; l = l->next)
		{
			const gchar *key = l->data;
			JsonNode *val_node = json_object_get_member(obj, key);
			GVariant *gval = NULL;

			switch (json_node_get_value_type(val_node))
			{
			case G_TYPE_STRING:
				gval = g_variant_new_string(json_node_get_string(val_node));
				break;
			case G_TYPE_INT64:
				gval = g_variant_new_int64(json_node_get_int(val_node));
				break;
			case G_TYPE_DOUBLE:
				gval = g_variant_new_double(json_node_get_double(val_node));
				break;
			case G_TYPE_BOOLEAN:
				gval = g_variant_new_boolean(json_node_get_boolean(val_node));
				break;
			default:
				if (JSON_NODE_HOLDS_NULL(val_node))
					gval = g_variant_new_string("");
				else
					gval = g_variant_new_string(
						json_node_get_string(val_node) ?
						json_node_get_string(val_node) : "");
				break;
			}

			if (gval != NULL)
				g_variant_builder_add(&row_builder, "{sv}", key,
				                      gval);
		}

		g_list_free(members);
		g_variant_builder_add(&top_builder, "a{sv}", &row_builder);
	}

	g_object_unref(parser);

	return bacon_structured_data_new(g_variant_builder_end(&top_builder));
}

/* ── operations ────────────────────────────────────────────────────── */

BaconStructuredData *
bacon_structured_data_filter(const BaconStructuredData *sd,
                              const gchar               *column,
                              const gchar               *op,
                              const gchar               *value)
{
	GVariantBuilder builder;
	guint i;

	g_return_val_if_fail(sd != NULL, NULL);
	g_return_val_if_fail(column != NULL, NULL);
	g_return_val_if_fail(op != NULL, NULL);
	g_return_val_if_fail(value != NULL, NULL);

	g_variant_builder_init(&builder, G_VARIANT_TYPE("aa{sv}"));

	for (i = 0; i < sd->n_rows; i++)
	{
		GVariant *val = bacon_structured_data_get_value(sd, i, column);
		gboolean match;

		match = compare_variant_to_string(val, op, value);
		if (val != NULL)
			g_variant_unref(val);

		if (match)
		{
			GVariant *row = bacon_structured_data_get_row(sd, i);
			g_variant_builder_add_value(&builder, row);
			g_variant_unref(row);
		}
	}

	return bacon_structured_data_new(g_variant_builder_end(&builder));
}

BaconStructuredData *
bacon_structured_data_select(const BaconStructuredData  *sd,
                              const gchar * const        *columns)
{
	GVariantBuilder top_builder;
	guint i;

	g_return_val_if_fail(sd != NULL, NULL);
	g_return_val_if_fail(columns != NULL, NULL);

	g_variant_builder_init(&top_builder, G_VARIANT_TYPE("aa{sv}"));

	for (i = 0; i < sd->n_rows; i++)
	{
		GVariantBuilder row_builder;
		guint j;

		g_variant_builder_init(&row_builder, G_VARIANT_TYPE("a{sv}"));

		for (j = 0; columns[j] != NULL; j++)
		{
			GVariant *val = bacon_structured_data_get_value(sd, i, columns[j]);
			if (val != NULL)
			{
				g_variant_builder_add(&row_builder, "{sv}",
				                      columns[j], val);
				g_variant_unref(val);
			}
		}

		g_variant_builder_add(&top_builder, "a{sv}", &row_builder);
	}

	return bacon_structured_data_new(g_variant_builder_end(&top_builder));
}

/* sort comparison context */
typedef struct
{
	const gchar *column;
	gboolean     descending;
	const BaconStructuredData *sd;
} SortCtx;

static gint
sort_compare_func(gconstpointer a, gconstpointer b, gpointer user_data)
{
	SortCtx *ctx = user_data;
	guint idx_a = GPOINTER_TO_UINT(*(const gpointer *)a);
	guint idx_b = GPOINTER_TO_UINT(*(const gpointer *)b);
	GVariant *va;
	GVariant *vb;
	gchar *sa;
	gchar *sb;
	gint cmp;

	va = bacon_structured_data_get_value(ctx->sd, idx_a, ctx->column);
	vb = bacon_structured_data_get_value(ctx->sd, idx_b, ctx->column);

	/* numeric comparison if both are numeric */
	if (va != NULL && vb != NULL &&
	    (g_variant_is_of_type(va, G_VARIANT_TYPE_INT64) ||
	     g_variant_is_of_type(va, G_VARIANT_TYPE_INT32) ||
	     g_variant_is_of_type(va, G_VARIANT_TYPE_UINT64) ||
	     g_variant_is_of_type(va, G_VARIANT_TYPE_UINT32) ||
	     g_variant_is_of_type(va, G_VARIANT_TYPE_DOUBLE)))
	{
		gdouble da, db;

		if (g_variant_is_of_type(va, G_VARIANT_TYPE_DOUBLE))
			da = g_variant_get_double(va);
		else if (g_variant_is_of_type(va, G_VARIANT_TYPE_INT64))
			da = (gdouble)g_variant_get_int64(va);
		else if (g_variant_is_of_type(va, G_VARIANT_TYPE_INT32))
			da = (gdouble)g_variant_get_int32(va);
		else if (g_variant_is_of_type(va, G_VARIANT_TYPE_UINT64))
			da = (gdouble)g_variant_get_uint64(va);
		else
			da = (gdouble)g_variant_get_uint32(va);

		if (g_variant_is_of_type(vb, G_VARIANT_TYPE_DOUBLE))
			db = g_variant_get_double(vb);
		else if (g_variant_is_of_type(vb, G_VARIANT_TYPE_INT64))
			db = (gdouble)g_variant_get_int64(vb);
		else if (g_variant_is_of_type(vb, G_VARIANT_TYPE_INT32))
			db = (gdouble)g_variant_get_int32(vb);
		else if (g_variant_is_of_type(vb, G_VARIANT_TYPE_UINT64))
			db = (gdouble)g_variant_get_uint64(vb);
		else
			db = (gdouble)g_variant_get_uint32(vb);

		g_variant_unref(va);
		g_variant_unref(vb);

		if (da < db)
			cmp = -1;
		else if (da > db)
			cmp = 1;
		else
			cmp = 0;

		return ctx->descending ? -cmp : cmp;
	}

	sa = variant_value_to_string(va);
	sb = variant_value_to_string(vb);

	if (va != NULL)
		g_variant_unref(va);
	if (vb != NULL)
		g_variant_unref(vb);

	cmp = strcmp(sa, sb);
	g_free(sa);
	g_free(sb);

	return ctx->descending ? -cmp : cmp;
}

BaconStructuredData *
bacon_structured_data_sort(const BaconStructuredData *sd,
                            const gchar               *column,
                            gboolean                   descending)
{
	GArray *indices;
	GVariantBuilder builder;
	SortCtx ctx;
	guint i;

	g_return_val_if_fail(sd != NULL, NULL);
	g_return_val_if_fail(column != NULL, NULL);

	/* build index array */
	indices = g_array_sized_new(FALSE, FALSE, sizeof(gpointer), sd->n_rows);
	for (i = 0; i < sd->n_rows; i++)
	{
		gpointer idx = GUINT_TO_POINTER(i);
		g_array_append_val(indices, idx);
	}

	ctx.column = column;
	ctx.descending = descending;
	ctx.sd = sd;

	g_array_sort_with_data(indices, sort_compare_func, &ctx);

	/* build sorted result */
	g_variant_builder_init(&builder, G_VARIANT_TYPE("aa{sv}"));
	for (i = 0; i < indices->len; i++)
	{
		guint idx = GPOINTER_TO_UINT(g_array_index(indices, gpointer, i));
		GVariant *row = bacon_structured_data_get_row(sd, idx);
		g_variant_builder_add_value(&builder, row);
		g_variant_unref(row);
	}

	g_array_unref(indices);

	return bacon_structured_data_new(g_variant_builder_end(&builder));
}

/* ── serialization (binary pipe transport) ─────────────────────────── */

/* Format: 4-byte magic "BSDT" + 4-byte LE length + GVariant bytes */

#define BSDT_MAGIC "BSDT"
#define BSDT_HEADER_SIZE 8

guint8 *
bacon_structured_data_serialize(const BaconStructuredData *sd,
                                 gsize                     *out_len)
{
	GBytes *bytes;
	gconstpointer raw;
	gsize raw_len;
	guint8 *buf;
	guint32 len32;

	g_return_val_if_fail(sd != NULL, NULL);
	g_return_val_if_fail(out_len != NULL, NULL);

	bytes = g_variant_get_data_as_bytes(sd->data);
	raw = g_bytes_get_data(bytes, &raw_len);

	*out_len = BSDT_HEADER_SIZE + raw_len;
	buf = g_malloc(*out_len);

	memcpy(buf, BSDT_MAGIC, 4);
	len32 = GUINT32_TO_LE((guint32)raw_len);
	memcpy(buf + 4, &len32, 4);
	memcpy(buf + BSDT_HEADER_SIZE, raw, raw_len);

	g_bytes_unref(bytes);
	return buf;
}

BaconStructuredData *
bacon_structured_data_deserialize(const guint8  *data,
                                   gsize          len,
                                   GError       **error)
{
	guint32 payload_len;
	GVariant *variant;
	GBytes *bytes;

	g_return_val_if_fail(data != NULL, NULL);

	if (len < BSDT_HEADER_SIZE || memcmp(data, BSDT_MAGIC, 4) != 0)
	{
		g_set_error(error, BACON_ERROR, BACON_ERROR_PARSE,
		            "Invalid structured data header");
		return NULL;
	}

	memcpy(&payload_len, data + 4, 4);
	payload_len = GUINT32_FROM_LE(payload_len);

	if ((gsize)payload_len + BSDT_HEADER_SIZE > len)
	{
		g_set_error(error, BACON_ERROR, BACON_ERROR_PARSE,
		            "Structured data truncated");
		return NULL;
	}

	bytes = g_bytes_new(data + BSDT_HEADER_SIZE, payload_len);
	variant = g_variant_new_from_bytes(G_VARIANT_TYPE("aa{sv}"),
	                                   bytes, FALSE);
	g_bytes_unref(bytes);

	if (variant == NULL)
	{
		g_set_error(error, BACON_ERROR, BACON_ERROR_PARSE,
		            "Failed to deserialize GVariant");
		return NULL;
	}

	return bacon_structured_data_new(variant);
}

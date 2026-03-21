/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-structured-data.h - Structured pipeline data (GVariant aa{sv}) */

#ifndef BACON_STRUCTURED_DATA_H
#define BACON_STRUCTURED_DATA_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>
#include "../bacon-types.h"

G_BEGIN_DECLS

#define BACON_TYPE_STRUCTURED_DATA (bacon_structured_data_get_type())

GType bacon_structured_data_get_type (void) G_GNUC_CONST;

/**
 * BaconStructuredData:
 *
 * A structured data set for typed pipelines. Wraps a GVariant of type
 * `aa{sv}` — an array of dictionaries. Each dictionary represents a
 * row, and each key-value pair represents a named column.
 *
 * This enables PowerShell-style object pipelines where structured
 * data flows between stages instead of raw text.
 *
 * This is a boxed type registered with the GLib type system.
 */
struct _BaconStructuredData
{
	GVariant *data;     /* type: aa{sv} — array of row dicts */
	gchar   **columns;  /* cached column names (NULL-terminated) */
	guint     n_rows;   /* cached row count */
};

/**
 * bacon_structured_data_new:
 * @data: (transfer none): a GVariant of type `aa{sv}`
 *
 * Creates a new #BaconStructuredData wrapping the given variant.
 * The variant is referenced (sunk if floating).
 *
 * Returns: (transfer full): a newly allocated #BaconStructuredData.
 *     Free with bacon_structured_data_free().
 */
BaconStructuredData *bacon_structured_data_new (GVariant *data);

/**
 * bacon_structured_data_new_empty:
 *
 * Creates a new empty #BaconStructuredData with zero rows.
 *
 * Returns: (transfer full): a newly allocated empty data set.
 */
BaconStructuredData *bacon_structured_data_new_empty (void);

/**
 * bacon_structured_data_copy:
 * @sd: a #BaconStructuredData
 *
 * Creates a deep copy of @sd.
 *
 * Returns: (transfer full): a newly allocated copy.
 */
BaconStructuredData *bacon_structured_data_copy (const BaconStructuredData *sd);

/**
 * bacon_structured_data_free:
 * @sd: (nullable): a #BaconStructuredData, or %NULL
 *
 * Frees all resources. Does nothing if @sd is %NULL.
 */
void bacon_structured_data_free (BaconStructuredData *sd);

/**
 * bacon_structured_data_get_variant:
 * @sd: a #BaconStructuredData
 *
 * Returns: (transfer none): the underlying GVariant (type aa{sv})
 */
GVariant *bacon_structured_data_get_variant (const BaconStructuredData *sd);

/**
 * bacon_structured_data_get_n_rows:
 * @sd: a #BaconStructuredData
 *
 * Returns: the number of rows in the data set
 */
guint bacon_structured_data_get_n_rows (const BaconStructuredData *sd);

/**
 * bacon_structured_data_get_columns:
 * @sd: a #BaconStructuredData
 *
 * Returns: (transfer none) (array zero-terminated=1): column names
 */
const gchar * const *bacon_structured_data_get_columns (const BaconStructuredData *sd);

/**
 * bacon_structured_data_get_row:
 * @sd: a #BaconStructuredData
 * @index: row index
 *
 * Returns: (transfer none) (nullable): the row as a GVariant a{sv},
 *     or %NULL if @index is out of range
 */
GVariant *bacon_structured_data_get_row (const BaconStructuredData *sd,
                                          guint                      index);

/**
 * bacon_structured_data_get_value:
 * @sd: a #BaconStructuredData
 * @row: row index
 * @column: column name
 *
 * Returns: (transfer full) (nullable): the value at (row, column),
 *     or %NULL if not found. Free with g_variant_unref().
 */
GVariant *bacon_structured_data_get_value (const BaconStructuredData *sd,
                                            guint                      row,
                                            const gchar               *column);

/**
 * bacon_structured_data_to_table:
 * @sd: a #BaconStructuredData
 * @show_header: whether to include a header row
 *
 * Renders the data as an aligned ASCII table.
 *
 * Returns: (transfer full): the rendered table string.
 *     Free with g_free().
 */
gchar *bacon_structured_data_to_table (const BaconStructuredData *sd,
                                        gboolean                   show_header);

/**
 * bacon_structured_data_to_json:
 * @sd: a #BaconStructuredData
 * @pretty: whether to pretty-print
 *
 * Serializes the data as a JSON array of objects.
 *
 * Returns: (transfer full): the JSON string. Free with g_free().
 */
gchar *bacon_structured_data_to_json (const BaconStructuredData *sd,
                                       gboolean                   pretty);

/**
 * bacon_structured_data_from_json:
 * @json: a JSON string (array of objects)
 * @error: (out) (optional): return location for error
 *
 * Parses a JSON array of objects into structured data.
 *
 * Returns: (transfer full) (nullable): the parsed data,
 *     or %NULL on error
 */
BaconStructuredData *bacon_structured_data_from_json (const gchar  *json,
                                                       GError      **error);

/**
 * bacon_structured_data_filter:
 * @sd: a #BaconStructuredData
 * @column: column name to filter on
 * @op: comparison operator ("==", "!=", ">", "<", ">=", "<=", "=~")
 * @value: value to compare against (as string, auto-converted)
 *
 * Returns a new data set containing only rows where the predicate
 * is satisfied.
 *
 * Returns: (transfer full): filtered data set
 */
BaconStructuredData *bacon_structured_data_filter (const BaconStructuredData *sd,
                                                    const gchar               *column,
                                                    const gchar               *op,
                                                    const gchar               *value);

/**
 * bacon_structured_data_select:
 * @sd: a #BaconStructuredData
 * @columns: (array zero-terminated=1): column names to keep
 *
 * Returns a new data set with only the specified columns.
 *
 * Returns: (transfer full): projected data set
 */
BaconStructuredData *bacon_structured_data_select (const BaconStructuredData  *sd,
                                                    const gchar * const        *columns);

/**
 * bacon_structured_data_sort:
 * @sd: a #BaconStructuredData
 * @column: column name to sort by
 * @descending: %TRUE for descending order
 *
 * Returns a new data set sorted by the given column.
 *
 * Returns: (transfer full): sorted data set
 */
BaconStructuredData *bacon_structured_data_sort (const BaconStructuredData *sd,
                                                  const gchar               *column,
                                                  gboolean                   descending);

/**
 * bacon_structured_data_serialize:
 * @sd: a #BaconStructuredData
 * @out_len: (out): length of returned data
 *
 * Serializes to a length-prefixed binary format for pipe transport.
 *
 * Returns: (transfer full) (array length=out_len): serialized bytes
 */
guint8 *bacon_structured_data_serialize (const BaconStructuredData *sd,
                                          gsize                     *out_len);

/**
 * bacon_structured_data_deserialize:
 * @data: (array length=len): serialized bytes
 * @len: length of data
 * @error: (out) (optional): return location for error
 *
 * Deserializes from the binary pipe transport format.
 *
 * Returns: (transfer full) (nullable): the deserialized data,
 *     or %NULL on error
 */
BaconStructuredData *bacon_structured_data_deserialize (const guint8  *data,
                                                         gsize          len,
                                                         GError       **error);

G_END_DECLS

#endif /* BACON_STRUCTURED_DATA_H */

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_SCAN_PRIVATE_H
#define BACON_SCAN_PRIVATE_H

#include <glib.h>

G_BEGIN_DECLS

/*
 * Finding where a quoted string, a substitution or a word ends in source
 * that has not been expanded yet.
 *
 * Several passes read a line before it is tokenized (comments, statement
 * splitting, keywords, braces, tildes, variables), and each toggled its
 * own flag at every double quote.  Inside "$( )" a quote belongs to the
 * command in the substitution, so a '"' in there ended the outer string
 * for some passes and the rest of the string was run as commands.  They
 * all ask here now.
 */

G_GNUC_INTERNAL const gchar *bacon_scan_quoted (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_substitution (const gchar *p,
                                                      gboolean     in_dquote);

G_GNUC_INTERNAL const gchar *bacon_scan_expansion (const gchar *p,
                                                   gboolean     in_dquote);

G_GNUC_INTERNAL const gchar *bacon_scan_paren (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_word (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_index (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_assignment (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_array (const gchar *p);

G_GNUC_INTERNAL gchar *bacon_scan_flatten_arrays (const gchar *text);

G_GNUC_INTERNAL const gchar *bacon_scan_subscript (const gchar  *p,
                                                   gchar       **subscript);

G_GNUC_INTERNAL gchar *bacon_scan_quote_subscripts (const gchar *text);

G_GNUC_INTERNAL guint bacon_scan_count_assignments (const gchar *text);

/* Where commands end, for the code that runs them one after another. */

G_GNUC_INTERNAL const gchar *bacon_scan_compound (const gchar *p,
                                                  gboolean    *open);

G_GNUC_INTERNAL const gchar *bacon_scan_statement (const gchar *p,
                                                   gboolean    *open);

G_GNUC_INTERNAL const gchar *bacon_scan_part (const gchar *p,
                                              gboolean    *open);

G_GNUC_INTERNAL const gchar *bacon_scan_until (const gchar        *p,
                                               const gchar *const *words);

G_GNUC_INTERNAL const gchar *bacon_scan_pattern (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_brace (const gchar *p);

G_GNUC_INTERNAL const gchar *bacon_scan_test (const gchar *p);

/* The operator of a here-document. */
typedef struct
{
	const gchar *start;      /* the "<<" */
	const gchar *end;        /* just past the delimiter */
	gchar       *delimiter;  /* owned, without its quotes */
	gboolean     strip_tabs; /* "<<-" */
	gboolean     literal;    /* the delimiter was quoted */
	gboolean     backtick;   /* inside `...`, which takes off a backslash */
} BaconHeredoc;

G_GNUC_INTERNAL GArray *bacon_scan_heredocs (const gchar *text);

G_GNUC_INTERNAL gboolean bacon_scan_is_open (const gchar *text);

G_GNUC_INTERNAL gboolean bacon_scan_in_quote (const gchar *text);

G_GNUC_INTERNAL gboolean bacon_scan_goes_on (const gchar *text);

G_END_DECLS

#endif /* BACON_SCAN_PRIVATE_H */

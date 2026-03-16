/*
 * bacon-lsp-analysis.c - Bacon-specific LSP analysis
 *
 * Provides completions, hover, document symbols, and semantic tokens
 * for bacon's hybrid shell/C language.
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-analysis.h"
#include "bacon-lsp-document.h"
#include "core/bacon-c-detect.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* LSP CompletionItemKind constants                                    */
/* ------------------------------------------------------------------ */

#define COMP_KIND_TEXT      1
#define COMP_KIND_FUNCTION  3
#define COMP_KIND_KEYWORD   14
#define COMP_KIND_OPERATOR  24
#define COMP_KIND_VARIABLE  6
#define COMP_KIND_STRUCT    22

/* ------------------------------------------------------------------ */
/* LSP SymbolKind constants                                            */
/* ------------------------------------------------------------------ */

#define SYM_KIND_FUNCTION  12
#define SYM_KIND_STRUCT    23
#define SYM_KIND_VARIABLE  13

/* ------------------------------------------------------------------ */
/* Semantic token type indices (must match legend in server caps)       */
/* ------------------------------------------------------------------ */

#define TOKEN_KEYWORD   0
#define TOKEN_TYPE      1
#define TOKEN_FUNCTION  2
#define TOKEN_VARIABLE  3
#define TOKEN_STRING    4
#define TOKEN_NUMBER    5
#define TOKEN_COMMENT   6
#define TOKEN_OPERATOR  7

/* ------------------------------------------------------------------ */
/* Builtin tables                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
    const gchar *name;
    const gchar *description;
} BaconBuiltinInfo;

static const BaconBuiltinInfo bacon_shell_builtins[] = {
    { "cd",       "Change the current working directory" },
    { "export",   "Set environment variable for child processes" },
    { "alias",    "Define a shell alias" },
    { "unalias",  "Remove a shell alias" },
    { "source",   "Execute commands from a file in the current shell" },
    { "history",  "Display or manipulate command history" },
    { "jobs",     "List active jobs" },
    { "fg",       "Move a job to the foreground" },
    { "bg",       "Move a job to the background" },
    { "type",     "Display information about a command" },
    { "set",      "Set or unset shell options and positional parameters" },
    { "exit",     "Exit the shell with an optional status code" },
    { "hash",     "Remember or report command locations" },
    { "pwd",      "Print the current working directory" },
    { "echo",     "Display a line of text" },
    { "test",     "Evaluate conditional expression" },
    { "true",     "Return successful exit status" },
    { "false",    "Return unsuccessful exit status" },
    { NULL, NULL }
};

static const gchar *shell_keywords[] = {
    "if", "then", "else", "elif", "fi",
    "while", "do", "done", "for", "in",
    "case", "esac", "until", "function", "select",
    NULL
};

static const gchar *shell_operators[] = {
    "|", "||", "&&", ">", ">>", "<", "<<", "2>", "2>>",
    NULL
};

static const gchar *c_control_keywords[] = {
    "if", "else", "for", "while", "do",
    "switch", "case", "default", "break", "continue",
    "return", "goto", "sizeof", "typedef", "struct",
    "union", "enum",
    NULL
};

typedef struct {
    const gchar *name;
    const gchar *description;
} GLibFunctionInfo;

static const GLibFunctionInfo glib_functions[] = {
    { "g_print",                       "GLib formatted output to stdout" },
    { "g_printerr",                    "GLib formatted output to stderr" },
    { "g_strdup",                      "Duplicate a string" },
    { "g_strdup_printf",               "Printf into a newly allocated string" },
    { "g_free",                        "Free memory allocated by GLib" },
    { "g_new",                         "Allocate memory for n structs" },
    { "g_new0",                        "Allocate zero-filled memory for n structs" },
    { "g_malloc",                      "Allocate n bytes of memory" },
    { "g_realloc",                     "Reallocate memory block" },
    { "g_list_append",                 "Add element to end of GList" },
    { "g_list_prepend",                "Add element to start of GList" },
    { "g_list_reverse",                "Reverse a GList" },
    { "g_list_sort",                   "Sort a GList" },
    { "g_list_length",                 "Get length of a GList" },
    { "g_list_free",                   "Free a GList" },
    { "g_hash_table_new",              "Create a new GHashTable" },
    { "g_hash_table_insert",           "Insert key/value into GHashTable" },
    { "g_hash_table_lookup",           "Look up a key in GHashTable" },
    { "g_hash_table_destroy",          "Destroy a GHashTable" },
    { "g_string_new",                  "Create a new GString" },
    { "g_string_append",              "Append to a GString" },
    { "g_string_free",                 "Free a GString" },
    { "g_file_get_contents",           "Read entire file into string" },
    { "g_file_set_contents",           "Write string to file atomically" },
    { "g_get_home_dir",                "Get user home directory" },
    { "g_get_user_name",               "Get current user name" },
    { "g_compute_checksum_for_string", "Compute checksum of a string" },
    { "g_date_time_new_now_local",     "Get current local date/time" },
    { "g_ascii_strup",                 "Convert string to uppercase (ASCII)" },
    { "g_ascii_strdown",               "Convert string to lowercase (ASCII)" },
    { NULL, NULL }
};

/* ------------------------------------------------------------------ */
/* Helper: add a completion item to the builder                        */
/* ------------------------------------------------------------------ */

static void
add_completion_item(JsonBuilder *b,
                    const gchar *label,
                    gint         kind,
                    const gchar *detail)
{
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "label");
    json_builder_add_string_value(b, label);
    json_builder_set_member_name(b, "kind");
    json_builder_add_int_value(b, kind);
    json_builder_set_member_name(b, "detail");
    json_builder_add_string_value(b, detail);
    json_builder_end_object(b);
}

/* ------------------------------------------------------------------ */
/* Helper: extract word at cursor position                             */
/* ------------------------------------------------------------------ */

static gchar *
word_at_position(const gchar *text, guint line, guint col)
{
    const gchar *p;
    guint current_line;
    const gchar *line_start;
    const gchar *word_start;
    const gchar *word_end;

    if (text == NULL)
        return NULL;

    /* Find the line */
    p = text;
    current_line = 0;
    while (current_line < line && *p != '\0') {
        if (*p == '\n')
            current_line++;
        p++;
    }

    if (current_line != line)
        return NULL;

    line_start = p;

    /* Advance to column */
    {
        guint i;

        for (i = 0; i < col && line_start[i] != '\0' && line_start[i] != '\n'; i++)
            ;  /* just advance */

        if (i < col)
            return NULL;

        p = line_start + i;
    }

    /* Walk backwards to find word start */
    word_start = p;
    while (word_start > line_start) {
        gchar c;

        c = *(word_start - 1);
        if (g_ascii_isalnum(c) || c == '_' || c == '$')
            word_start--;
        else
            break;
    }

    /* Walk forwards to find word end */
    word_end = p;
    while (*word_end != '\0' && *word_end != '\n') {
        if (g_ascii_isalnum(*word_end) || *word_end == '_')
            word_end++;
        else
            break;
    }

    if (word_end <= word_start)
        return NULL;

    return g_strndup(word_start, (gsize)(word_end - word_start));
}

/* ------------------------------------------------------------------ */
/* Helper: make a range object                                         */
/* ------------------------------------------------------------------ */

static JsonObject *
make_range(guint sl, guint sc, guint el, guint ec)
{
    JsonObject *range;
    JsonObject *start;
    JsonObject *end;
    JsonNode   *snode;
    JsonNode   *enode;

    start = json_object_new();
    json_object_set_int_member(start, "line",      (gint64) sl);
    json_object_set_int_member(start, "character", (gint64) sc);

    end = json_object_new();
    json_object_set_int_member(end, "line",      (gint64) el);
    json_object_set_int_member(end, "character", (gint64) ec);

    snode = json_node_new(JSON_NODE_OBJECT);
    json_node_set_object(snode, start);
    json_object_unref(start);

    enode = json_node_new(JSON_NODE_OBJECT);
    json_node_set_object(enode, end);
    json_object_unref(end);

    range = json_object_new();
    json_object_set_member(range, "start", snode);
    json_object_set_member(range, "end",   enode);
    return range;
}

/* ------------------------------------------------------------------ */
/* bacon_lsp_complete                                                  */
/* ------------------------------------------------------------------ */

JsonNode *
bacon_lsp_complete(BaconLspDocument *doc,
                   guint             line,
                   guint             col)
{
    BaconLspRegion *region;
    JsonBuilder    *b;
    JsonNode       *root;

    b = json_builder_new();
    json_builder_begin_object(b);

    json_builder_set_member_name(b, "isIncomplete");
    json_builder_add_boolean_value(b, FALSE);

    json_builder_set_member_name(b, "items");
    json_builder_begin_array(b);

    if (doc == NULL)
        goto finish;

    region = bacon_lsp_document_region_at(doc, line, col);

    if (region == NULL || region->language == BACON_LSP_LANG_SHELL) {
        /* Shell completions */
        guint i;

        for (i = 0; bacon_shell_builtins[i].name != NULL; i++) {
            add_completion_item(b,
                                bacon_shell_builtins[i].name,
                                COMP_KIND_FUNCTION,
                                bacon_shell_builtins[i].description);
        }

        for (i = 0; shell_keywords[i] != NULL; i++) {
            add_completion_item(b,
                                shell_keywords[i],
                                COMP_KIND_KEYWORD,
                                "Shell keyword");
        }

        for (i = 0; shell_operators[i] != NULL; i++) {
            add_completion_item(b,
                                shell_operators[i],
                                COMP_KIND_OPERATOR,
                                "Shell operator");
        }
    }

    if (region != NULL && region->language == BACON_LSP_LANG_C) {
        /* C type keywords */
        guint i;

        for (i = 0; bacon_c_type_keywords[i] != NULL; i++) {
            add_completion_item(b,
                                bacon_c_type_keywords[i],
                                COMP_KIND_KEYWORD,
                                "C type keyword");
        }

        /* GLib functions */
        for (i = 0; glib_functions[i].name != NULL; i++) {
            add_completion_item(b,
                                glib_functions[i].name,
                                COMP_KIND_FUNCTION,
                                glib_functions[i].description);
        }

        /* C control keywords */
        for (i = 0; c_control_keywords[i] != NULL; i++) {
            add_completion_item(b,
                                c_control_keywords[i],
                                COMP_KIND_KEYWORD,
                                "C control keyword");
        }
    }

finish:
    json_builder_end_array(b);  /* items */
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

/* ------------------------------------------------------------------ */
/* bacon_lsp_hover                                                     */
/* ------------------------------------------------------------------ */

JsonNode *
bacon_lsp_hover(BaconLspDocument *doc,
                guint             line,
                guint             col)
{
    gchar       *word;
    const gchar *md_text;
    JsonBuilder *b;
    JsonNode    *root;
    guint        i;

    if (doc == NULL)
        return NULL;

    word = word_at_position(doc->text, line, col);
    if (word == NULL)
        return NULL;

    md_text = NULL;

    /* Check shell builtins */
    for (i = 0; bacon_shell_builtins[i].name != NULL; i++) {
        if (g_strcmp0(word, bacon_shell_builtins[i].name) == 0) {
            md_text = bacon_shell_builtins[i].description;
            break;
        }
    }

    /* Check GLib functions */
    if (md_text == NULL) {
        for (i = 0; glib_functions[i].name != NULL; i++) {
            if (g_strcmp0(word, glib_functions[i].name) == 0) {
                md_text = glib_functions[i].description;
                break;
            }
        }
    }

    /* Check shell keywords */
    if (md_text == NULL) {
        for (i = 0; shell_keywords[i] != NULL; i++) {
            if (g_strcmp0(word, shell_keywords[i]) == 0) {
                md_text = "Shell keyword";
                break;
            }
        }
    }

    /* Check C control keywords */
    if (md_text == NULL) {
        for (i = 0; c_control_keywords[i] != NULL; i++) {
            if (g_strcmp0(word, c_control_keywords[i]) == 0) {
                md_text = "C control keyword";
                break;
            }
        }
    }

    /* Check C type keywords */
    if (md_text == NULL) {
        for (i = 0; bacon_c_type_keywords[i] != NULL; i++) {
            if (g_strcmp0(word, bacon_c_type_keywords[i]) == 0) {
                md_text = "C type keyword";
                break;
            }
        }
    }

    g_free(word);

    if (md_text == NULL)
        return NULL;

    /* Build Hover response */
    b = json_builder_new();
    json_builder_begin_object(b);

    json_builder_set_member_name(b, "contents");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "kind");
    json_builder_add_string_value(b, "markdown");
    json_builder_set_member_name(b, "value");
    json_builder_add_string_value(b, md_text);
    json_builder_end_object(b);

    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

/* ------------------------------------------------------------------ */
/* bacon_lsp_document_symbols                                          */
/* ------------------------------------------------------------------ */

JsonNode *
bacon_lsp_document_symbols(BaconLspDocument *doc)
{
    JsonBuilder *b;
    JsonNode    *root;
    GSList      *l;

    b = json_builder_new();
    json_builder_begin_array(b);

    if (doc == NULL)
        goto finish;

    for (l = doc->regions; l != NULL; l = l->next) {
        BaconLspRegion *r;
        gchar         **lines;
        guint           line_idx;
        guint           j;

        r = l->data;
        if (r->text == NULL)
            continue;

        lines = g_strsplit(r->text, "\n", -1);
        if (lines == NULL)
            continue;

        line_idx = r->start_line;

        if (r->language == BACON_LSP_LANG_C) {
            /* Scan for C function definitions using is_file_scope */
            for (j = 0; lines[j] != NULL; j++, line_idx++) {
                const gchar *ln;
                guint        name_len;
                const gchar *paren;
                const gchar *name_start;
                gchar       *name;
                JsonObject  *range;
                JsonObject  *sel_range;
                JsonNode    *rnode;
                JsonNode    *snode;

                ln = lines[j];

                /* Skip blank lines and preprocessor directives */
                while (*ln == ' ' || *ln == '\t')
                    ln++;
                if (*ln == '\0' || *ln == '#')
                    continue;

                if (!bacon_c_detect_is_file_scope(lines[j]))
                    continue;

                /* Try to extract function name: look for '(' */
                paren = strchr(ln, '(');
                if (paren == NULL)
                    continue;

                /* Walk backwards from paren to find identifier */
                name_start = paren - 1;
                while (name_start > ln && (*name_start == ' ' || *name_start == '\t'))
                    name_start--;
                if (name_start <= ln)
                    continue;

                /* Find start of identifier */
                while (name_start > ln &&
                       (g_ascii_isalnum(*(name_start - 1)) || *(name_start - 1) == '_'))
                    name_start--;

                name_len = (guint)(paren - name_start);
                /* Trim trailing whitespace from name */
                while (name_len > 0 &&
                       (name_start[name_len - 1] == ' ' || name_start[name_len - 1] == '\t'))
                    name_len--;

                if (name_len == 0)
                    continue;

                name = g_strndup(name_start, name_len);

                range = make_range(line_idx, 0, line_idx,
                                   (guint)strlen(lines[j]));
                sel_range = make_range(line_idx,
                                       (guint)(name_start - lines[j]),
                                       line_idx,
                                       (guint)(name_start - lines[j]) + name_len);

                rnode = json_node_new(JSON_NODE_OBJECT);
                json_node_set_object(rnode, range);
                json_object_unref(range);

                snode = json_node_new(JSON_NODE_OBJECT);
                json_node_set_object(snode, sel_range);
                json_object_unref(sel_range);

                json_builder_begin_object(b);
                json_builder_set_member_name(b, "name");
                json_builder_add_string_value(b, name);
                json_builder_set_member_name(b, "kind");
                json_builder_add_int_value(b, SYM_KIND_FUNCTION);
                json_builder_set_member_name(b, "range");
                json_builder_add_value(b, rnode);
                json_builder_set_member_name(b, "selectionRange");
                json_builder_add_value(b, snode);
                json_builder_end_object(b);

                g_free(name);
            }
        } else if (r->language == BACON_LSP_LANG_SHELL) {
            /* Scan for shell function definitions */
            for (j = 0; lines[j] != NULL; j++, line_idx++) {
                const gchar *ln;
                const gchar *name_start;
                const gchar *name_end;
                gchar       *name;
                guint        name_len;
                JsonObject  *range;
                JsonObject  *sel_range;
                JsonNode    *rnode;
                JsonNode    *snode;

                ln = lines[j];

                /* Skip leading whitespace */
                while (*ln == ' ' || *ln == '\t')
                    ln++;

                if (*ln == '\0')
                    continue;

                name = NULL;

                /* Pattern 1: "function name" or "function name ()" */
                if (g_str_has_prefix(ln, "function ")) {
                    name_start = ln + 9;
                    while (*name_start == ' ' || *name_start == '\t')
                        name_start++;
                    name_end = name_start;
                    while (g_ascii_isalnum(*name_end) || *name_end == '_' || *name_end == '-')
                        name_end++;
                    name_len = (guint)(name_end - name_start);
                    if (name_len > 0)
                        name = g_strndup(name_start, name_len);
                }

                /* Pattern 2: "name () {" or "name()" */
                if (name == NULL) {
                    const gchar *paren;

                    paren = strstr(ln, "()");
                    if (paren != NULL && paren > ln) {
                        name_end = paren;
                        /* Trim whitespace before () */
                        while (name_end > ln &&
                               (*(name_end - 1) == ' ' || *(name_end - 1) == '\t'))
                            name_end--;
                        name_start = name_end;
                        while (name_start > ln &&
                               (g_ascii_isalnum(*(name_start - 1)) ||
                                *(name_start - 1) == '_' ||
                                *(name_start - 1) == '-'))
                            name_start--;
                        name_len = (guint)(name_end - name_start);
                        if (name_len > 0 && name_start == ln)
                            name = g_strndup(name_start, name_len);
                    }
                }

                if (name == NULL)
                    continue;

                range = make_range(line_idx, 0, line_idx,
                                   (guint)strlen(lines[j]));
                sel_range = make_range(line_idx,
                                       (guint)(ln - lines[j]),
                                       line_idx,
                                       (guint)(ln - lines[j]) + (guint)strlen(name));

                rnode = json_node_new(JSON_NODE_OBJECT);
                json_node_set_object(rnode, range);
                json_object_unref(range);

                snode = json_node_new(JSON_NODE_OBJECT);
                json_node_set_object(snode, sel_range);
                json_object_unref(sel_range);

                json_builder_begin_object(b);
                json_builder_set_member_name(b, "name");
                json_builder_add_string_value(b, name);
                json_builder_set_member_name(b, "kind");
                json_builder_add_int_value(b, SYM_KIND_FUNCTION);
                json_builder_set_member_name(b, "range");
                json_builder_add_value(b, rnode);
                json_builder_set_member_name(b, "selectionRange");
                json_builder_add_value(b, snode);
                json_builder_end_object(b);

                g_free(name);
            }
        }

        g_strfreev(lines);
    }

finish:
    json_builder_end_array(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

/* ------------------------------------------------------------------ */
/* Semantic tokens helpers                                             */
/* ------------------------------------------------------------------ */

static void
emit_token(GArray *tokens,
           guint   line,
           guint   col,
           guint   length,
           guint   token_type,
           guint   token_modifiers,
           guint  *prev_line,
           guint  *prev_col)
{
    guint delta_line;
    guint delta_col;

    delta_line = line - *prev_line;
    delta_col = (delta_line == 0) ? (col - *prev_col) : col;

    g_array_append_val(tokens, delta_line);
    g_array_append_val(tokens, delta_col);
    g_array_append_val(tokens, length);
    g_array_append_val(tokens, token_type);
    g_array_append_val(tokens, token_modifiers);

    *prev_line = line;
    *prev_col = col;
}

static gboolean
is_c_keyword(const gchar *word)
{
    guint i;

    for (i = 0; c_control_keywords[i] != NULL; i++) {
        if (g_strcmp0(word, c_control_keywords[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static gboolean
is_c_type(const gchar *word)
{
    guint i;

    for (i = 0; bacon_c_type_keywords[i] != NULL; i++) {
        if (g_strcmp0(word, bacon_c_type_keywords[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static gboolean
is_shell_keyword(const gchar *word)
{
    guint i;

    for (i = 0; shell_keywords[i] != NULL; i++) {
        if (g_strcmp0(word, shell_keywords[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* Semantic tokens: tokenize a C region                                */
/* ------------------------------------------------------------------ */

static void
tokenize_c_region(BaconLspRegion *r,
                  GArray         *tokens,
                  guint          *prev_line,
                  guint          *prev_col)
{
    gchar **lines;
    guint   line_idx;
    guint   j;

    if (r->text == NULL)
        return;

    lines = g_strsplit(r->text, "\n", -1);
    if (lines == NULL)
        return;

    line_idx = r->start_line;

    for (j = 0; lines[j] != NULL; j++, line_idx++) {
        const gchar *p;
        guint        col_offset;

        p = lines[j];
        col_offset = (j == 0) ? r->start_col : 0;

        while (*p != '\0') {
            guint cur_col;

            cur_col = col_offset + (guint)(p - lines[j]);

            /* Skip whitespace */
            if (*p == ' ' || *p == '\t') {
                p++;
                continue;
            }

            /* Line comment */
            if (p[0] == '/' && p[1] == '/') {
                guint len;

                len = (guint)strlen(p);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_COMMENT, 0, prev_line, prev_col);
                break;  /* rest of line is comment */
            }

            /* Block comment start — simplified: only handles single-line */
            if (p[0] == '/' && p[1] == '*') {
                const gchar *end;
                guint len;

                end = strstr(p + 2, "*/");
                if (end != NULL) {
                    len = (guint)(end - p + 2);
                    emit_token(tokens, line_idx, cur_col, len,
                               TOKEN_COMMENT, 0, prev_line, prev_col);
                    p += len;
                    continue;
                } else {
                    len = (guint)strlen(p);
                    emit_token(tokens, line_idx, cur_col, len,
                               TOKEN_COMMENT, 0, prev_line, prev_col);
                    break;
                }
            }

            /* String literal */
            if (*p == '"') {
                const gchar *start;
                guint len;

                start = p;
                p++;
                while (*p != '\0' && *p != '"') {
                    if (*p == '\\' && *(p + 1) != '\0')
                        p++;
                    p++;
                }
                if (*p == '"')
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_STRING, 0, prev_line, prev_col);
                continue;
            }

            /* Character literal */
            if (*p == '\'') {
                const gchar *start;
                guint len;

                start = p;
                p++;
                while (*p != '\0' && *p != '\'') {
                    if (*p == '\\' && *(p + 1) != '\0')
                        p++;
                    p++;
                }
                if (*p == '\'')
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_STRING, 0, prev_line, prev_col);
                continue;
            }

            /* Number */
            if (g_ascii_isdigit(*p) ||
                (*p == '.' && g_ascii_isdigit(*(p + 1)))) {
                const gchar *start;
                guint len;

                start = p;
                /* hex prefix */
                if (*p == '0' && (*(p + 1) == 'x' || *(p + 1) == 'X'))
                    p += 2;
                while (g_ascii_isxdigit(*p) || *p == '.' ||
                       *p == 'e' || *p == 'E' ||
                       *p == 'u' || *p == 'U' ||
                       *p == 'l' || *p == 'L')
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_NUMBER, 0, prev_line, prev_col);
                continue;
            }

            /* Identifier or keyword */
            if (g_ascii_isalpha(*p) || *p == '_') {
                const gchar *start;
                guint len;
                gchar *word;
                guint tok_type;

                start = p;
                while (g_ascii_isalnum(*p) || *p == '_')
                    p++;
                len = (guint)(p - start);
                word = g_strndup(start, len);

                if (is_c_keyword(word))
                    tok_type = TOKEN_KEYWORD;
                else if (is_c_type(word))
                    tok_type = TOKEN_TYPE;
                else if (*p == '(')
                    tok_type = TOKEN_FUNCTION;
                else
                    tok_type = TOKEN_VARIABLE;

                emit_token(tokens, line_idx, cur_col, len,
                           tok_type, 0, prev_line, prev_col);
                g_free(word);
                continue;
            }

            /* Operators and other punctuation — skip */
            p++;
        }
    }

    g_strfreev(lines);
}

/* ------------------------------------------------------------------ */
/* Semantic tokens: tokenize a shell region                            */
/* ------------------------------------------------------------------ */

static void
tokenize_shell_region(BaconLspRegion *r,
                      GArray         *tokens,
                      guint          *prev_line,
                      guint          *prev_col)
{
    gchar **lines;
    guint   line_idx;
    guint   j;

    if (r->text == NULL)
        return;

    lines = g_strsplit(r->text, "\n", -1);
    if (lines == NULL)
        return;

    line_idx = r->start_line;

    for (j = 0; lines[j] != NULL; j++, line_idx++) {
        const gchar *p;
        guint        col_offset;

        p = lines[j];
        col_offset = (j == 0) ? r->start_col : 0;

        while (*p != '\0') {
            guint cur_col;

            cur_col = col_offset + (guint)(p - lines[j]);

            /* Skip whitespace */
            if (*p == ' ' || *p == '\t') {
                p++;
                continue;
            }

            /* Comment */
            if (*p == '#') {
                guint len;

                len = (guint)strlen(p);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_COMMENT, 0, prev_line, prev_col);
                break;  /* rest of line is comment */
            }

            /* Variable ($VAR, ${VAR}, $1, etc.) */
            if (*p == '$') {
                const gchar *start;
                guint len;

                start = p;
                p++;
                if (*p == '{') {
                    p++;
                    while (*p != '\0' && *p != '}')
                        p++;
                    if (*p == '}')
                        p++;
                } else {
                    while (g_ascii_isalnum(*p) || *p == '_')
                        p++;
                }
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_VARIABLE, 0, prev_line, prev_col);
                continue;
            }

            /* Double-quoted string */
            if (*p == '"') {
                const gchar *start;
                guint len;

                start = p;
                p++;
                while (*p != '\0' && *p != '"') {
                    if (*p == '\\' && *(p + 1) != '\0')
                        p++;
                    p++;
                }
                if (*p == '"')
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_STRING, 0, prev_line, prev_col);
                continue;
            }

            /* Single-quoted string */
            if (*p == '\'') {
                const gchar *start;
                guint len;

                start = p;
                p++;
                while (*p != '\0' && *p != '\'')
                    p++;
                if (*p == '\'')
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_STRING, 0, prev_line, prev_col);
                continue;
            }

            /* Number */
            if (g_ascii_isdigit(*p)) {
                const gchar *start;
                guint len;

                start = p;
                while (g_ascii_isdigit(*p))
                    p++;
                len = (guint)(p - start);
                emit_token(tokens, line_idx, cur_col, len,
                           TOKEN_NUMBER, 0, prev_line, prev_col);
                continue;
            }

            /* Identifier / keyword */
            if (g_ascii_isalpha(*p) || *p == '_') {
                const gchar *start;
                guint len;
                gchar *word;
                guint tok_type;

                start = p;
                while (g_ascii_isalnum(*p) || *p == '_' || *p == '-')
                    p++;
                len = (guint)(p - start);
                word = g_strndup(start, len);

                if (is_shell_keyword(word))
                    tok_type = TOKEN_KEYWORD;
                else
                    tok_type = TOKEN_VARIABLE;

                emit_token(tokens, line_idx, cur_col, len,
                           tok_type, 0, prev_line, prev_col);
                g_free(word);
                continue;
            }

            /* Other characters — skip */
            p++;
        }
    }

    g_strfreev(lines);
}

/* ------------------------------------------------------------------ */
/* bacon_lsp_semantic_tokens                                           */
/* ------------------------------------------------------------------ */

JsonNode *
bacon_lsp_semantic_tokens(BaconLspDocument *doc)
{
    JsonBuilder *b;
    JsonNode    *root;
    GArray      *tokens;
    guint        prev_line;
    guint        prev_col;
    GSList      *l;
    guint        i;

    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "data");
    json_builder_begin_array(b);

    if (doc == NULL)
        goto finish;

    tokens = g_array_new(FALSE, FALSE, sizeof(guint));
    prev_line = 0;
    prev_col = 0;

    for (l = doc->regions; l != NULL; l = l->next) {
        BaconLspRegion *r;

        r = l->data;

        if (r->language == BACON_LSP_LANG_C)
            tokenize_c_region(r, tokens, &prev_line, &prev_col);
        else if (r->language == BACON_LSP_LANG_SHELL)
            tokenize_shell_region(r, tokens, &prev_line, &prev_col);
    }

    /* Write token data to JSON array */
    for (i = 0; i < tokens->len; i++) {
        json_builder_add_int_value(b,
                                   (gint64)g_array_index(tokens, guint, i));
    }

    g_array_unref(tokens);

finish:
    json_builder_end_array(b);  /* data */
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

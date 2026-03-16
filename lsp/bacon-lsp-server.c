/*
 * bacon-lsp-server.c - Main LSP server for the Bacon language server
 *
 * Reads JSON-RPC messages from stdin, dispatches them to the
 * appropriate handler, and writes responses to stdout.  Delegates
 * to clangd for C regions and bash-language-server for shell regions,
 * merging results with bacon-specific analysis.
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-server.h"
#include "bacon-lsp-io.h"
#include "bacon-lsp-document.h"
#include "bacon-lsp-clangd-backend.h"
#include "bacon-lsp-bash-backend.h"
#include "bacon-lsp-analysis.h"
#include "bacon-lsp-region.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* JSON-RPC standard error codes                                       */
/* ------------------------------------------------------------------ */

#define JSONRPC_PARSE_ERROR      (-32700)
#define JSONRPC_INVALID_REQUEST  (-32600)
#define JSONRPC_METHOD_NOT_FOUND (-32601)
#define JSONRPC_INVALID_PARAMS   (-32602)
#define JSONRPC_INTERNAL_ERROR   (-32603)

/* ------------------------------------------------------------------ */
/* LSP-specific error codes                                            */
/* ------------------------------------------------------------------ */

#define LSP_ERROR_SERVER_NOT_INITIALIZED (-32002)

/* ------------------------------------------------------------------ */
/* Signals                                                             */
/* ------------------------------------------------------------------ */

enum
{
    SIGNAL_DOCUMENT_CHANGED,
    SIGNAL_DIAGNOSTICS_READY,
    N_SIGNALS
};

static guint signals[N_SIGNALS];

/* ------------------------------------------------------------------ */
/* BaconLspServer GObject                                              */
/* ------------------------------------------------------------------ */

struct _BaconLspServer
{
    GObject                parent_instance;
    GHashTable            *documents;
    BaconLspClangdBackend *clangd;
    BaconLspBashBackend   *bash;
    gboolean               initialized;
    gboolean               shutdown_requested;
};

G_DEFINE_FINAL_TYPE(BaconLspServer, bacon_lsp_server, G_TYPE_OBJECT)

/* ------------------------------------------------------------------ */
/* GObject lifecycle                                                   */
/* ------------------------------------------------------------------ */

static void
bacon_lsp_server_finalize(GObject *object)
{
    BaconLspServer *self = BACON_LSP_SERVER(object);

    if (self->documents != NULL)
        g_hash_table_destroy(self->documents);

    if (self->clangd != NULL)
        g_object_unref(self->clangd);

    if (self->bash != NULL)
        g_object_unref(self->bash);

    G_OBJECT_CLASS(bacon_lsp_server_parent_class)->finalize(object);
}

static void
bacon_lsp_server_class_init(BaconLspServerClass *klass)
{
    GObjectClass *obj_class = G_OBJECT_CLASS(klass);

    obj_class->finalize = bacon_lsp_server_finalize;

    signals[SIGNAL_DOCUMENT_CHANGED] =
        g_signal_new("document-changed",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     0, NULL, NULL, NULL,
                     G_TYPE_NONE, 2,
                     G_TYPE_STRING,  /* uri */
                     G_TYPE_INT);    /* version */

    signals[SIGNAL_DIAGNOSTICS_READY] =
        g_signal_new("diagnostics-ready",
                     G_TYPE_FROM_CLASS(klass),
                     G_SIGNAL_RUN_LAST,
                     0, NULL, NULL, NULL,
                     G_TYPE_NONE, 1,
                     G_TYPE_STRING); /* uri */
}

static void
bacon_lsp_server_init(BaconLspServer *self)
{
    self->documents          = bacon_lsp_document_store_new();
    self->clangd             = NULL;
    self->bash               = NULL;
    self->initialized        = FALSE;
    self->shutdown_requested = FALSE;
}

/* ------------------------------------------------------------------ */
/* Construction                                                        */
/* ------------------------------------------------------------------ */

BaconLspServer *
bacon_lsp_server_new(void)
{
    return g_object_new(BACON_TYPE_LSP_SERVER, NULL);
}

/* ------------------------------------------------------------------ */
/* Convenience JSON accessors                                          */
/* ------------------------------------------------------------------ */

static const gchar *
get_string(JsonObject *obj, const gchar *key)
{
    if (obj == NULL)
        return NULL;
    if (!json_object_has_member(obj, key))
        return NULL;
    return json_object_get_string_member(obj, key);
}

static gint64
get_int(JsonObject *obj, const gchar *key, gint64 def)
{
    if (obj == NULL)
        return def;
    if (!json_object_has_member(obj, key))
        return def;
    return json_object_get_int_member(obj, key);
}

static JsonObject *
get_object(JsonObject *obj, const gchar *key)
{
    if (obj == NULL)
        return NULL;
    if (!json_object_has_member(obj, key))
        return NULL;
    return json_object_get_object_member(obj, key);
}

/* ------------------------------------------------------------------ */
/* Helper: make_range                                                  */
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
/* Helper: extract position from params                                */
/* ------------------------------------------------------------------ */

static void
extract_position(JsonObject *params, gchar **uri, guint *line, guint *col)
{
    JsonObject *td;
    JsonObject *pos;

    td = get_object(params, "textDocument");
    *uri = g_strdup(get_string(td, "uri"));

    pos = get_object(params, "position");
    *line = (guint)get_int(pos, "line", 0);
    *col = (guint)get_int(pos, "character", 0);
}

/* ------------------------------------------------------------------ */
/* Helper: filter regions by language type                              */
/* ------------------------------------------------------------------ */

static GSList *
filter_regions(GSList *regions, BaconLspLanguage language)
{
    GSList *result;
    GSList *l;

    result = NULL;
    for (l = regions; l != NULL; l = l->next) {
        BaconLspRegion *r = l->data;

        if (r->language == language)
            result = g_slist_prepend(result, r);
    }
    return g_slist_reverse(result);
}

/* ------------------------------------------------------------------ */
/* Helper: sync document regions to backends                           */
/* ------------------------------------------------------------------ */

static void
sync_to_backends(BaconLspServer   *self,
                 BaconLspDocument *doc)
{
    GSList *c_regions;
    GSList *shell_regions;

    if (doc == NULL)
        return;

    /* Sync C regions to clangd */
    if (self->clangd != NULL) {
        c_regions = filter_regions(doc->regions, BACON_LSP_LANG_C);
        bacon_lsp_clangd_backend_sync_regions(self->clangd,
                                               doc->uri,
                                               c_regions,
                                               doc->version);
        g_slist_free(c_regions);
    }

    /* Sync shell regions to bash-language-server */
    if (self->bash != NULL) {
        shell_regions = filter_regions(doc->regions, BACON_LSP_LANG_SHELL);
        bacon_lsp_bash_backend_sync_regions(self->bash,
                                             doc->uri,
                                             shell_regions,
                                             doc->version);
        g_slist_free(shell_regions);
    }
}

/* ------------------------------------------------------------------ */
/* Helper: push diagnostics for a document                             */
/* ------------------------------------------------------------------ */

static void
push_diagnostics(BaconLspServer *self, BaconLspDocument *doc)
{
    JsonObject *params;
    JsonArray  *diags;
    JsonNode   *anode;
    JsonNode   *pnode;
    GSList     *l;

    if (doc == NULL)
        return;

    params = json_object_new();
    json_object_set_string_member(params, "uri", doc->uri);
    json_object_set_int_member(params, "version", (gint64)doc->version);

    diags = json_array_new();

    for (l = doc->diagnostics; l != NULL; l = l->next) {
        BaconLspDiagnostic *d;
        JsonObject         *diag;
        JsonObject         *range;
        JsonNode           *rnode;
        JsonNode           *dnode;

        d     = (BaconLspDiagnostic *)l->data;
        range = make_range(d->start_line, d->start_col,
                           d->end_line,   d->end_col);

        rnode = json_node_new(JSON_NODE_OBJECT);
        json_node_set_object(rnode, range);
        json_object_unref(range);

        diag = json_object_new();
        json_object_set_member(diag, "range", rnode);
        json_object_set_int_member(diag, "severity", (gint64)d->severity);
        json_object_set_string_member(diag, "message",
                                      d->message ? d->message : "");
        if (d->code != NULL)
            json_object_set_string_member(diag, "code", d->code);
        json_object_set_string_member(diag, "source", "bacon-lsp");

        dnode = json_node_new(JSON_NODE_OBJECT);
        json_node_set_object(dnode, diag);
        json_object_unref(diag);
        json_array_add_element(diags, dnode);
    }

    anode = json_node_new(JSON_NODE_ARRAY);
    json_node_set_array(anode, diags);
    json_array_unref(diags);
    json_object_set_member(params, "diagnostics", anode);

    pnode = json_node_new(JSON_NODE_OBJECT);
    json_node_set_object(pnode, params);
    json_object_unref(params);

    bacon_lsp_send_notification("textDocument/publishDiagnostics", pnode);

    g_signal_emit(self, signals[SIGNAL_DIAGNOSTICS_READY], 0, doc->uri);
}

/* ------------------------------------------------------------------ */
/* Handle: initialize                                                  */
/* ------------------------------------------------------------------ */

static void
handle_initialize(BaconLspServer *self, gint64 id, JsonObject *params)
{
    JsonBuilder *b;
    JsonNode    *result;
    const gchar *root_uri;
    gchar       *root_path;
    GError      *error;

    (void)params;

    self->initialized = TRUE;

    /* Start clangd backend */
    root_uri = NULL;
    root_path = NULL;
    if (params != NULL)
        root_uri = get_string(params, "rootUri");
    if (root_uri != NULL && g_str_has_prefix(root_uri, "file://"))
        root_path = g_filename_from_uri(root_uri, NULL, NULL);

    self->clangd = bacon_lsp_clangd_backend_new();
    error = NULL;
    if (!bacon_lsp_backend_start(BACON_LSP_BACKEND(self->clangd),
                                  root_path, &error)) {
        g_printerr("LSP: clangd backend failed to start: %s\n",
                   error ? error->message : "(unknown)");
        g_clear_error(&error);
        g_object_unref(self->clangd);
        self->clangd = NULL;
    }

    /* Start bash-language-server backend */
    self->bash = bacon_lsp_bash_backend_new();
    error = NULL;
    if (!bacon_lsp_backend_start(BACON_LSP_BACKEND(self->bash),
                                  root_path, &error)) {
        g_printerr("LSP: bash backend failed to start: %s\n",
                   error ? error->message : "(unknown)");
        g_clear_error(&error);
        g_object_unref(self->bash);
        self->bash = NULL;
    }

    g_free(root_path);

    /* Build ServerCapabilities */
    b = json_builder_new();
    json_builder_begin_object(b);

    json_builder_set_member_name(b, "capabilities");
    json_builder_begin_object(b);

    /* textDocumentSync = Full */
    json_builder_set_member_name(b, "textDocumentSync");
    json_builder_add_int_value(b, 1);

    /* completionProvider */
    json_builder_set_member_name(b, "completionProvider");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "triggerCharacters");
    json_builder_begin_array(b);
    json_builder_add_string_value(b, ".");
    json_builder_add_string_value(b, ">");
    json_builder_add_string_value(b, "(");
    json_builder_add_string_value(b, " ");
    json_builder_add_string_value(b, "_");
    json_builder_end_array(b);
    json_builder_end_object(b);

    json_builder_set_member_name(b, "hoverProvider");
    json_builder_add_boolean_value(b, TRUE);

    json_builder_set_member_name(b, "definitionProvider");
    json_builder_add_boolean_value(b, TRUE);

    json_builder_set_member_name(b, "documentSymbolProvider");
    json_builder_add_boolean_value(b, TRUE);

    /* semanticTokensProvider */
    json_builder_set_member_name(b, "semanticTokensProvider");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "legend");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "tokenTypes");
    json_builder_begin_array(b);
    json_builder_add_string_value(b, "keyword");
    json_builder_add_string_value(b, "type");
    json_builder_add_string_value(b, "function");
    json_builder_add_string_value(b, "variable");
    json_builder_add_string_value(b, "string");
    json_builder_add_string_value(b, "number");
    json_builder_add_string_value(b, "comment");
    json_builder_add_string_value(b, "operator");
    json_builder_end_array(b);
    json_builder_set_member_name(b, "tokenModifiers");
    json_builder_begin_array(b);
    json_builder_add_string_value(b, "declaration");
    json_builder_add_string_value(b, "readonly");
    json_builder_end_array(b);
    json_builder_end_object(b);  /* legend */
    json_builder_set_member_name(b, "full");
    json_builder_add_boolean_value(b, TRUE);
    json_builder_end_object(b);  /* semanticTokensProvider */

    json_builder_end_object(b);  /* capabilities */

    json_builder_set_member_name(b, "serverInfo");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "name");
    json_builder_add_string_value(b, "bacon-language-server");
    json_builder_set_member_name(b, "version");
    json_builder_add_string_value(b, "0.1.0");
    json_builder_end_object(b);

    json_builder_end_object(b);

    result = json_builder_get_root(b);
    bacon_lsp_send_response(id, result);
    json_node_unref(result);
    g_object_unref(b);
}

/* ------------------------------------------------------------------ */
/* Handle: initialized                                                 */
/* ------------------------------------------------------------------ */

static void
handle_initialized(BaconLspServer *self, JsonObject *params)
{
    (void)self;
    (void)params;
    /* Backends already started in handle_initialize */
}

/* ------------------------------------------------------------------ */
/* Handle: shutdown                                                    */
/* ------------------------------------------------------------------ */

static void
handle_shutdown(BaconLspServer *self, gint64 id)
{
    self->shutdown_requested = TRUE;

    /* Stop backends */
    if (self->clangd != NULL)
        bacon_lsp_backend_stop(BACON_LSP_BACKEND(self->clangd));
    if (self->bash != NULL)
        bacon_lsp_backend_stop(BACON_LSP_BACKEND(self->bash));

    bacon_lsp_send_response(id, NULL);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/didOpen                                        */
/* ------------------------------------------------------------------ */

static void
handle_did_open(BaconLspServer *self, JsonObject *params)
{
    JsonObject     *td;
    const gchar    *uri;
    const gchar    *text;
    gint64          version;
    BaconLspDocument *doc;

    td      = get_object(params, "textDocument");
    uri     = get_string(td, "uri");
    text    = get_string(td, "text");
    version = get_int(td, "version", 0);

    if (uri == NULL) {
        g_printerr("LSP: didOpen missing textDocument.uri\n");
        return;
    }

    doc = bacon_lsp_document_store_open(self->documents, uri,
                                         text, (gint)version);
    sync_to_backends(self, doc);
    push_diagnostics(self, doc);

    g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0,
                  uri, (gint)version);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/didChange                                      */
/* ------------------------------------------------------------------ */

static void
handle_did_change(BaconLspServer *self, JsonObject *params)
{
    JsonObject       *td;
    JsonArray        *changes;
    const gchar      *uri;
    gint64            version;
    BaconLspDocument *doc;

    td      = get_object(params, "textDocument");
    uri     = get_string(td, "uri");
    version = get_int(td, "version", 0);

    if (uri == NULL) {
        g_printerr("LSP: didChange missing textDocument.uri\n");
        return;
    }

    changes = NULL;
    if (json_object_has_member(params, "contentChanges"))
        changes = json_object_get_array_member(params, "contentChanges");

    if (changes != NULL && json_array_get_length(changes) > 0) {
        JsonObject  *change;
        const gchar *text;

        change = json_array_get_object_element(changes, 0);
        text   = get_string(change, "text");

        doc = bacon_lsp_document_store_get(self->documents, uri);
        if (doc != NULL) {
            bacon_lsp_document_update(doc, text, (gint)version);
            sync_to_backends(self, doc);
            push_diagnostics(self, doc);

            g_signal_emit(self, signals[SIGNAL_DOCUMENT_CHANGED], 0,
                          uri, (gint)version);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/didClose                                       */
/* ------------------------------------------------------------------ */

static void
handle_did_close(BaconLspServer *self, JsonObject *params)
{
    JsonObject  *td;
    const gchar *uri;
    JsonObject  *diag_params;
    JsonArray   *empty_diags;
    JsonNode    *anode;
    JsonNode    *pnode;

    td  = get_object(params, "textDocument");
    uri = get_string(td, "uri");

    if (uri == NULL) {
        g_printerr("LSP: didClose missing textDocument.uri\n");
        return;
    }

    /* Clear diagnostics */
    empty_diags = json_array_new();
    anode = json_node_new(JSON_NODE_ARRAY);
    json_node_set_array(anode, empty_diags);
    json_array_unref(empty_diags);

    diag_params = json_object_new();
    json_object_set_string_member(diag_params, "uri", uri);
    json_object_set_member(diag_params, "diagnostics", anode);

    pnode = json_node_new(JSON_NODE_OBJECT);
    json_node_set_object(pnode, diag_params);
    json_object_unref(diag_params);

    bacon_lsp_send_notification("textDocument/publishDiagnostics", pnode);

    /* Close in backends */
    if (self->clangd != NULL)
        bacon_lsp_backend_close(BACON_LSP_BACKEND(self->clangd), uri);
    if (self->bash != NULL)
        bacon_lsp_backend_close(BACON_LSP_BACKEND(self->bash), uri);

    bacon_lsp_document_store_close(self->documents, uri);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/completion                                     */
/* ------------------------------------------------------------------ */

static void
handle_completion(BaconLspServer *self, gint64 id, JsonObject *params)
{
    gchar            *uri;
    guint             line;
    guint             col;
    BaconLspDocument *doc;
    BaconLspRegion   *region;
    JsonNode         *backend_result;
    JsonNode         *analysis_result;

    uri = NULL;
    extract_position(params, &uri, &line, &col);

    if (uri == NULL) {
        bacon_lsp_send_error(id, JSONRPC_INVALID_PARAMS,
                             "completion: missing textDocument.uri");
        return;
    }

    doc = bacon_lsp_document_store_get(self->documents, uri);
    region = NULL;
    if (doc != NULL)
        region = bacon_lsp_document_region_at(doc, line, col);

    backend_result = NULL;

    if (region != NULL && region->language == BACON_LSP_LANG_C &&
        self->clangd != NULL) {
        backend_result = bacon_lsp_backend_completion(
                             BACON_LSP_BACKEND(self->clangd),
                             uri, line, col);
    } else if ((region == NULL ||
                region->language == BACON_LSP_LANG_SHELL) &&
               self->bash != NULL) {
        backend_result = bacon_lsp_backend_completion(
                             BACON_LSP_BACKEND(self->bash),
                             uri, line, col);
    }

    /* Get bacon analysis completions */
    analysis_result = bacon_lsp_complete(doc, line, col);

    /*
     * Merge: if we have a backend result, try to merge items from
     * both.  Otherwise just send the analysis result.
     */
    if (backend_result != NULL && analysis_result != NULL) {
        /*
         * Backend result might be a CompletionList object or an array.
         * Analysis result is always a CompletionList object.
         * Send analysis result which includes bacon-specific items.
         * The backend results are complementary.
         */
        json_node_unref(backend_result);
        bacon_lsp_send_response(id, analysis_result);
        json_node_unref(analysis_result);
    } else if (backend_result != NULL) {
        bacon_lsp_send_response(id, backend_result);
        json_node_unref(backend_result);
    } else if (analysis_result != NULL) {
        bacon_lsp_send_response(id, analysis_result);
        json_node_unref(analysis_result);
    } else {
        bacon_lsp_send_response(id, NULL);
    }

    g_free(uri);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/hover                                          */
/* ------------------------------------------------------------------ */

static void
handle_hover(BaconLspServer *self, gint64 id, JsonObject *params)
{
    gchar            *uri;
    guint             line;
    guint             col;
    BaconLspDocument *doc;
    BaconLspRegion   *region;
    JsonNode         *backend_result;
    JsonNode         *analysis_result;

    uri = NULL;
    extract_position(params, &uri, &line, &col);

    if (uri == NULL) {
        bacon_lsp_send_response(id, NULL);
        return;
    }

    doc = bacon_lsp_document_store_get(self->documents, uri);
    region = NULL;
    if (doc != NULL)
        region = bacon_lsp_document_region_at(doc, line, col);

    backend_result = NULL;

    if (region != NULL && region->language == BACON_LSP_LANG_C &&
        self->clangd != NULL) {
        backend_result = bacon_lsp_backend_hover(
                             BACON_LSP_BACKEND(self->clangd),
                             uri, line, col);
    } else if ((region == NULL ||
                region->language == BACON_LSP_LANG_SHELL) &&
               self->bash != NULL) {
        backend_result = bacon_lsp_backend_hover(
                             BACON_LSP_BACKEND(self->bash),
                             uri, line, col);
    }

    /* Prefer backend result; fall back to bacon analysis */
    if (backend_result != NULL) {
        bacon_lsp_send_response(id, backend_result);
        json_node_unref(backend_result);
    } else {
        analysis_result = bacon_lsp_hover(doc, line, col);
        if (analysis_result != NULL) {
            bacon_lsp_send_response(id, analysis_result);
            json_node_unref(analysis_result);
        } else {
            bacon_lsp_send_response(id, NULL);
        }
    }

    g_free(uri);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/definition                                     */
/* ------------------------------------------------------------------ */

static void
handle_definition(BaconLspServer *self, gint64 id, JsonObject *params)
{
    gchar            *uri;
    guint             line;
    guint             col;
    BaconLspDocument *doc;
    BaconLspRegion   *region;
    JsonNode         *result;

    uri = NULL;
    extract_position(params, &uri, &line, &col);

    if (uri == NULL) {
        bacon_lsp_send_response(id, NULL);
        return;
    }

    doc = bacon_lsp_document_store_get(self->documents, uri);
    region = NULL;
    if (doc != NULL)
        region = bacon_lsp_document_region_at(doc, line, col);

    result = NULL;

    /* Delegate to clangd for C regions */
    if (region != NULL && region->language == BACON_LSP_LANG_C &&
        self->clangd != NULL) {
        result = bacon_lsp_backend_definition(
                     BACON_LSP_BACKEND(self->clangd),
                     uri, line, col);
    }

    /* Try bash backend for shell regions */
    if (result == NULL &&
        (region == NULL || region->language == BACON_LSP_LANG_SHELL) &&
        self->bash != NULL) {
        result = bacon_lsp_backend_definition(
                     BACON_LSP_BACKEND(self->bash),
                     uri, line, col);
    }

    if (result != NULL) {
        bacon_lsp_send_response(id, result);
        json_node_unref(result);
    } else {
        bacon_lsp_send_response(id, NULL);
    }

    g_free(uri);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/documentSymbol                                 */
/* ------------------------------------------------------------------ */

static void
handle_document_symbol(BaconLspServer *self, gint64 id, JsonObject *params)
{
    JsonObject       *td;
    const gchar      *uri;
    BaconLspDocument *doc;
    JsonNode         *result;

    td  = get_object(params, "textDocument");
    uri = get_string(td, "uri");

    if (uri == NULL) {
        bacon_lsp_send_response(id, NULL);
        return;
    }

    doc = bacon_lsp_document_store_get(self->documents, uri);
    result = bacon_lsp_document_symbols(doc);

    bacon_lsp_send_response(id, result);
    json_node_unref(result);
}

/* ------------------------------------------------------------------ */
/* Handle: textDocument/semanticTokens/full                            */
/* ------------------------------------------------------------------ */

static void
handle_semantic_tokens(BaconLspServer *self, gint64 id, JsonObject *params)
{
    JsonObject       *td;
    const gchar      *uri;
    BaconLspDocument *doc;
    JsonNode         *result;

    td  = get_object(params, "textDocument");
    uri = get_string(td, "uri");

    if (uri == NULL) {
        bacon_lsp_send_response(id, NULL);
        return;
    }

    doc = bacon_lsp_document_store_get(self->documents, uri);
    result = bacon_lsp_semantic_tokens(doc);

    bacon_lsp_send_response(id, result);
    json_node_unref(result);
}

/* ------------------------------------------------------------------ */
/* Main loop                                                           */
/* ------------------------------------------------------------------ */

gint
bacon_lsp_server_run(BaconLspServer *self)
{
    g_return_val_if_fail(BACON_IS_LSP_SERVER(self), 1);

    g_printerr("bacon-language-server: starting\n");

    while (TRUE) {
        GError      *error = NULL;
        gchar       *msg;
        JsonParser  *parser;
        JsonNode    *root;
        JsonObject  *obj;
        const gchar *method;
        gint64       id;

        msg = bacon_lsp_read_message(&error);
        if (msg == NULL) {
            if (error != NULL) {
                g_warning("Read error: %s", error->message);
                g_error_free(error);
            }
            break;
        }

        parser = json_parser_new();
        if (!json_parser_load_from_data(parser, msg, -1, NULL)) {
            g_free(msg);
            g_object_unref(parser);
            bacon_lsp_send_error(-1, JSONRPC_PARSE_ERROR, "Parse error");
            continue;
        }

        root = json_parser_get_root(parser);
        if (root == NULL ||
            json_node_get_node_type(root) != JSON_NODE_OBJECT) {
            g_free(msg);
            g_object_unref(parser);
            bacon_lsp_send_error(-1, JSONRPC_INVALID_REQUEST,
                                 "Invalid Request");
            continue;
        }

        obj = json_node_get_object(root);

        method = NULL;
        if (json_object_has_member(obj, "method"))
            method = json_object_get_string_member(obj, "method");

        id = -1;
        if (json_object_has_member(obj, "id"))
            id = json_object_get_int_member(obj, "id");

        /* Dispatch */
        if (method != NULL) {
            JsonObject *method_params = NULL;

            if (json_object_has_member(obj, "params"))
                method_params = json_object_get_object_member(obj, "params");

            if (g_strcmp0(method, "initialize") == 0)
                handle_initialize(self, id, method_params);
            else if (g_strcmp0(method, "initialized") == 0)
                handle_initialized(self, method_params);
            else if (g_strcmp0(method, "shutdown") == 0)
                handle_shutdown(self, id);
            else if (g_strcmp0(method, "exit") == 0) {
                g_free(msg);
                g_object_unref(parser);
                break;
            } else if (g_strcmp0(method, "$/cancelRequest") == 0) {
                /* No-op in single-threaded server */
            } else if (!self->initialized && id >= 0) {
                bacon_lsp_send_error(id, LSP_ERROR_SERVER_NOT_INITIALIZED,
                                     "Server not yet initialized");
            } else if (self->initialized) {
                if (g_strcmp0(method, "textDocument/didOpen") == 0)
                    handle_did_open(self, method_params);
                else if (g_strcmp0(method, "textDocument/didChange") == 0)
                    handle_did_change(self, method_params);
                else if (g_strcmp0(method, "textDocument/didClose") == 0)
                    handle_did_close(self, method_params);
                else if (g_strcmp0(method, "textDocument/completion") == 0)
                    handle_completion(self, id, method_params);
                else if (g_strcmp0(method, "textDocument/hover") == 0)
                    handle_hover(self, id, method_params);
                else if (g_strcmp0(method, "textDocument/definition") == 0)
                    handle_definition(self, id, method_params);
                else if (g_strcmp0(method, "textDocument/documentSymbol") == 0)
                    handle_document_symbol(self, id, method_params);
                else if (g_strcmp0(method, "textDocument/semanticTokens/full") == 0)
                    handle_semantic_tokens(self, id, method_params);
                else if (id >= 0)
                    bacon_lsp_send_error(id, JSONRPC_METHOD_NOT_FOUND,
                                         "Method not found");
            }
        }

        g_free(msg);
        g_object_unref(parser);
    }

    g_printerr("bacon-language-server: exiting\n");

    return self->shutdown_requested ? 0 : 1;
}

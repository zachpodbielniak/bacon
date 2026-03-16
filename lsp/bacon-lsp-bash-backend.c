/*
 * bacon-lsp-bash-backend.c - bash-language-server integration backend
 *
 * Spawns bash-language-server as a subprocess, builds virtual .sh
 * files from shell regions preserving line alignment, and proxies
 * LSP requests.
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "bacon-lsp-bash-backend.h"
#include "bacon-lsp-backend.h"
#include "bacon-lsp-region.h"

#include <gio/gio.h>
#include <json-glib/json-glib.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Types                                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    gchar    *virt_text;   /* current virtual .sh content */
    gboolean  opened;      /* whether didOpen has been sent */
    gint      version;
} BaconBashVirtualDoc;

struct _BaconLspBashBackend
{
    GObject           parent_instance;
    GSubprocess      *proc;
    GOutputStream    *bash_stdin;
    GInputStream     *bash_stdout;
    GDataInputStream *bash_data_stream;
    GHashTable       *uri_state;   /* URI -> BaconBashVirtualDoc */
    gint64            next_id;
    gboolean          running;
};

static void bacon_lsp_bash_backend_iface_init(BaconLspBackendInterface *iface);

G_DEFINE_TYPE_WITH_CODE(BaconLspBashBackend, bacon_lsp_bash_backend,
                        G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(BACON_TYPE_LSP_BACKEND,
                                              bacon_lsp_bash_backend_iface_init))

/* ------------------------------------------------------------------ */
/* Virtual doc lifecycle                                               */
/* ------------------------------------------------------------------ */

static BaconBashVirtualDoc *
bash_virtual_doc_new(void)
{
    BaconBashVirtualDoc *vdoc;

    vdoc = g_new0(BaconBashVirtualDoc, 1);
    vdoc->virt_text = NULL;
    vdoc->opened = FALSE;
    vdoc->version = 0;
    return vdoc;
}

static void
bash_virtual_doc_free(BaconBashVirtualDoc *vdoc)
{
    if (vdoc == NULL)
        return;
    g_free(vdoc->virt_text);
    g_free(vdoc);
}

/* ------------------------------------------------------------------ */
/* JSON-RPC communication with bash-language-server subprocess         */
/* ------------------------------------------------------------------ */

static void
send_to_bash_ls(BaconLspBashBackend *self,
                const gchar         *json_str)
{
    gchar *msg;
    gsize  len;
    gsize  written;

    if (!self->running || self->bash_stdin == NULL)
        return;

    len = strlen(json_str);
    msg = g_strdup_printf("Content-Length: %" G_GSIZE_FORMAT "\r\n\r\n%s",
                          len, json_str);
    g_output_stream_write_all(self->bash_stdin, msg, strlen(msg),
                              &written, NULL, NULL);
    g_output_stream_flush(self->bash_stdin, NULL, NULL);
    g_free(msg);
}

static gchar *
read_from_bash_ls(BaconLspBashBackend *self)
{
    gsize   content_length;
    gchar  *body;
    gsize   bytes_read;

    if (!self->running || self->bash_data_stream == NULL)
        return NULL;

    /* Read headers until empty line */
    content_length = 0;
    for (;;) {
        gchar  *line;
        gsize   line_len;
        GError *err = NULL;

        line = g_data_input_stream_read_line(self->bash_data_stream,
                                             &line_len, NULL, &err);
        if (line == NULL) {
            g_clear_error(&err);
            return NULL;
        }

        /* Strip trailing \r */
        if (line_len > 0 && line[line_len - 1] == '\r')
            line[line_len - 1] = '\0';

        /* Empty line = end of headers */
        if (line[0] == '\0') {
            g_free(line);
            break;
        }

        if (strncmp(line, "Content-Length: ", 16) == 0)
            content_length = (gsize)g_ascii_strtoll(line + 16, NULL, 10);

        g_free(line);
    }

    if (content_length == 0)
        return NULL;

    body = g_malloc(content_length + 1);
    g_input_stream_read_all(G_INPUT_STREAM(self->bash_data_stream),
                            body, content_length,
                            &bytes_read, NULL, NULL);
    body[content_length] = '\0';

    if (bytes_read < content_length) {
        g_free(body);
        return NULL;
    }

    return body;
}

/* ------------------------------------------------------------------ */
/* JSON-RPC message builders                                           */
/* ------------------------------------------------------------------ */

static gchar *
build_jsonrpc_request(BaconLspBashBackend *self,
                      const gchar         *method,
                      JsonNode            *params)
{
    JsonBuilder   *b;
    JsonGenerator *gen;
    JsonNode      *root;
    gchar         *json;

    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "jsonrpc");
    json_builder_add_string_value(b, "2.0");
    json_builder_set_member_name(b, "id");
    json_builder_add_int_value(b, self->next_id++);
    json_builder_set_member_name(b, "method");
    json_builder_add_string_value(b, method);
    json_builder_set_member_name(b, "params");
    if (params != NULL)
        json_builder_add_value(b, params);
    else
        json_builder_begin_object(b), json_builder_end_object(b);
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    gen = json_generator_new();
    json_generator_set_root(gen, root);
    json = json_generator_to_data(gen, NULL);

    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return json;
}

static gchar *
build_jsonrpc_notification(const gchar *method,
                           JsonNode    *params)
{
    JsonBuilder   *b;
    JsonGenerator *gen;
    JsonNode      *root;
    gchar         *json;

    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "jsonrpc");
    json_builder_add_string_value(b, "2.0");
    json_builder_set_member_name(b, "method");
    json_builder_add_string_value(b, method);
    json_builder_set_member_name(b, "params");
    if (params != NULL)
        json_builder_add_value(b, params);
    else
        json_builder_begin_object(b), json_builder_end_object(b);
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    gen = json_generator_new();
    json_generator_set_root(gen, root);
    json = json_generator_to_data(gen, NULL);

    json_node_unref(root);
    g_object_unref(gen);
    g_object_unref(b);
    return json;
}


/* ------------------------------------------------------------------ */
/* Initialize handshake                                                */
/* ------------------------------------------------------------------ */

static JsonNode *
build_initialize_params(void)
{
    JsonBuilder *b;
    JsonNode    *root;

    b = json_builder_new();
    json_builder_begin_object(b);

    json_builder_set_member_name(b, "processId");
    json_builder_add_int_value(b, (gint64)getpid());

    json_builder_set_member_name(b, "capabilities");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "textDocument");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "completion");
    json_builder_begin_object(b);
    json_builder_end_object(b);
    json_builder_set_member_name(b, "hover");
    json_builder_begin_object(b);
    json_builder_end_object(b);
    json_builder_set_member_name(b, "definition");
    json_builder_begin_object(b);
    json_builder_end_object(b);
    json_builder_end_object(b);
    json_builder_end_object(b);

    json_builder_set_member_name(b, "rootUri");
    json_builder_add_null_value(b);

    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

static gboolean
send_initialize(BaconLspBashBackend *self)
{
    JsonNode *params;
    gchar    *json;
    gchar    *response;

    params = build_initialize_params();
    json = build_jsonrpc_request(self, "initialize", params);

    send_to_bash_ls(self, json);
    g_free(json);

    /* Read and discard the initialize response */
    response = read_from_bash_ls(self);
    g_free(response);

    /* Send initialized notification */
    json = build_jsonrpc_notification("initialized", NULL);
    send_to_bash_ls(self, json);
    g_free(json);

    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Start / stop bash-language-server subprocess                        */
/* ------------------------------------------------------------------ */

static gboolean
start_bash_ls(BaconLspBashBackend *self,
              const gchar         *workspace_root,
              GError             **error)
{
    GSubprocessLauncher *launcher;
    gchar *path;

    (void)workspace_root;

    /* Try to find bash-language-server */
    path = g_find_program_in_path("bash-language-server");
    if (path == NULL) {
        g_debug("bash-language-server not found, shell features disabled");
        return TRUE;  /* Not an error — graceful degradation */
    }
    g_free(path);

    launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE |
        G_SUBPROCESS_FLAGS_STDOUT_PIPE |
        G_SUBPROCESS_FLAGS_STDERR_SILENCE);

    self->proc = g_subprocess_launcher_spawn(launcher, error,
        "bash-language-server", "start", NULL);
    g_object_unref(launcher);

    if (self->proc == NULL)
        return FALSE;

    self->bash_stdin = g_subprocess_get_stdin_pipe(self->proc);
    self->bash_stdout = g_subprocess_get_stdout_pipe(self->proc);
    self->bash_data_stream = g_data_input_stream_new(self->bash_stdout);
    g_data_input_stream_set_newline_type(self->bash_data_stream,
                                         G_DATA_STREAM_NEWLINE_TYPE_LF);
    self->running = TRUE;

    /* Send initialize handshake */
    if (!send_initialize(self)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "bash-language-server initialize handshake failed");
        return FALSE;
    }

    return TRUE;
}

static void
stop_bash_ls(BaconLspBashBackend *self)
{
    if (!self->running)
        return;

    self->running = FALSE;

    /* Send shutdown request */
    if (self->bash_stdin != NULL) {
        gchar *json;
        gchar *response;

        json = build_jsonrpc_request(self, "shutdown", NULL);
        send_to_bash_ls(self, json);
        g_free(json);

        /* Read shutdown response */
        response = read_from_bash_ls(self);
        g_free(response);

        /* Send exit notification */
        json = build_jsonrpc_notification("exit", NULL);
        send_to_bash_ls(self, json);
        g_free(json);
    }

    if (self->proc != NULL) {
        g_subprocess_force_exit(self->proc);
        g_subprocess_wait(self->proc, NULL, NULL);
    }

    g_clear_object(&self->bash_data_stream);
    g_clear_object(&self->proc);
    self->bash_stdin = NULL;
    self->bash_stdout = NULL;
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: sync                                     */
/* ------------------------------------------------------------------ */

static void
bash_backend_sync(BaconLspBackend *backend,
                  const gchar     *uri,
                  const gchar     *text,
                  gint             version)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(backend);
    BaconBashVirtualDoc *vdoc;
    gchar *virt_text;
    JsonBuilder *b;
    JsonNode *params;
    gchar *json;

    if (!self->running)
        return;

    /* Get or create virtual doc state */
    vdoc = g_hash_table_lookup(self->uri_state, uri);
    if (vdoc == NULL) {
        vdoc = bash_virtual_doc_new();
        g_hash_table_insert(self->uri_state, g_strdup(uri), vdoc);
    }
    vdoc->version = version;

    /*
     * For the basic sync interface (no pre-parsed regions), treat the
     * entire text as shell content.  Region-based sync is available
     * via bacon_lsp_bash_backend_sync_regions().
     */
    virt_text = g_strdup(text);

    g_free(vdoc->virt_text);
    vdoc->virt_text = g_strdup(virt_text);

    /* Build and send to bash-language-server */
    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "textDocument");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "uri");
    json_builder_add_string_value(b, uri);

    if (!vdoc->opened) {
        /* didOpen */
        json_builder_set_member_name(b, "languageId");
        json_builder_add_string_value(b, "shellscript");
        json_builder_set_member_name(b, "version");
        json_builder_add_int_value(b, vdoc->version);
        json_builder_set_member_name(b, "text");
        json_builder_add_string_value(b, virt_text);
        json_builder_end_object(b);
        json_builder_end_object(b);

        params = json_builder_get_root(b);
        json = build_jsonrpc_notification("textDocument/didOpen", params);
        send_to_bash_ls(self, json);
        g_free(json);

        vdoc->opened = TRUE;
    } else {
        /* didChange — full sync */
        json_builder_set_member_name(b, "version");
        json_builder_add_int_value(b, vdoc->version);
        json_builder_end_object(b);

        json_builder_set_member_name(b, "contentChanges");
        json_builder_begin_array(b);
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "text");
        json_builder_add_string_value(b, virt_text);
        json_builder_end_object(b);
        json_builder_end_array(b);
        json_builder_end_object(b);

        params = json_builder_get_root(b);
        json = build_jsonrpc_notification("textDocument/didChange", params);
        send_to_bash_ls(self, json);
        g_free(json);
    }

    g_object_unref(b);
    g_free(virt_text);
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: close                                    */
/* ------------------------------------------------------------------ */

static void
bash_backend_close(BaconLspBackend *backend,
                   const gchar     *uri)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(backend);
    BaconBashVirtualDoc *vdoc;

    if (!self->running)
        return;

    vdoc = g_hash_table_lookup(self->uri_state, uri);
    if (vdoc == NULL)
        return;

    if (vdoc->opened) {
        JsonBuilder *b;
        JsonNode    *params;
        gchar       *json;

        b = json_builder_new();
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "textDocument");
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "uri");
        json_builder_add_string_value(b, uri);
        json_builder_end_object(b);
        json_builder_end_object(b);

        params = json_builder_get_root(b);
        json = build_jsonrpc_notification("textDocument/didClose", params);
        send_to_bash_ls(self, json);
        g_free(json);
        g_object_unref(b);
    }

    g_hash_table_remove(self->uri_state, uri);
}

/* ------------------------------------------------------------------ */
/* Helper: build textDocument/position params                          */
/* ------------------------------------------------------------------ */

static JsonNode *
build_position_params(const gchar *uri,
                      guint        line,
                      guint        col)
{
    JsonBuilder *b;
    JsonNode    *root;

    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "textDocument");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "uri");
    json_builder_add_string_value(b, uri);
    json_builder_end_object(b);
    json_builder_set_member_name(b, "position");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "line");
    json_builder_add_int_value(b, line);
    json_builder_set_member_name(b, "character");
    json_builder_add_int_value(b, col);
    json_builder_end_object(b);
    json_builder_end_object(b);

    root = json_builder_get_root(b);
    g_object_unref(b);
    return root;
}

/* ------------------------------------------------------------------ */
/* Helper: parse result from JSON-RPC response                         */
/* ------------------------------------------------------------------ */

static JsonNode *
parse_response_result(const gchar *response_json)
{
    JsonParser *parser;
    JsonNode   *root;
    JsonObject *obj;
    JsonNode   *result;

    if (response_json == NULL)
        return NULL;

    parser = json_parser_new();
    if (!json_parser_load_from_data(parser, response_json, -1, NULL)) {
        g_object_unref(parser);
        return NULL;
    }

    root = json_parser_get_root(parser);
    if (root == NULL || !JSON_NODE_HOLDS_OBJECT(root)) {
        g_object_unref(parser);
        return NULL;
    }

    obj = json_node_get_object(root);
    if (!json_object_has_member(obj, "result")) {
        g_object_unref(parser);
        return NULL;
    }

    result = json_node_copy(json_object_get_member(obj, "result"));
    g_object_unref(parser);
    return result;
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: completion                                */
/* ------------------------------------------------------------------ */

static JsonNode *
bash_backend_completion(BaconLspBackend *backend,
                        const gchar     *uri,
                        guint            line,
                        guint            col)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(backend);
    JsonNode *params;
    gchar    *json;
    gchar    *response;
    JsonNode *result;

    if (!self->running)
        return NULL;

    if (g_hash_table_lookup(self->uri_state, uri) == NULL)
        return NULL;

    /*
     * Line alignment is 1:1 — no translation needed.
     * Lines from C regions are blank in the virtual .sh, so
     * bash-language-server will simply return no results for them.
     */
    params = build_position_params(uri, line, col);
    json = build_jsonrpc_request(self, "textDocument/completion", params);
    send_to_bash_ls(self, json);
    g_free(json);

    response = read_from_bash_ls(self);
    result = parse_response_result(response);
    g_free(response);

    return result;
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: hover                                    */
/* ------------------------------------------------------------------ */

static JsonNode *
bash_backend_hover(BaconLspBackend *backend,
                   const gchar     *uri,
                   guint            line,
                   guint            col)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(backend);
    JsonNode *params;
    gchar    *json;
    gchar    *response;
    JsonNode *result;

    if (!self->running)
        return NULL;

    if (g_hash_table_lookup(self->uri_state, uri) == NULL)
        return NULL;

    params = build_position_params(uri, line, col);
    json = build_jsonrpc_request(self, "textDocument/hover", params);
    send_to_bash_ls(self, json);
    g_free(json);

    response = read_from_bash_ls(self);
    result = parse_response_result(response);
    g_free(response);

    return result;
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: definition                               */
/* ------------------------------------------------------------------ */

static JsonNode *
bash_backend_definition(BaconLspBackend *backend,
                        const gchar     *uri,
                        guint            line,
                        guint            col)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(backend);
    JsonNode *params;
    gchar    *json;
    gchar    *response;
    JsonNode *result;

    if (!self->running)
        return NULL;

    if (g_hash_table_lookup(self->uri_state, uri) == NULL)
        return NULL;

    params = build_position_params(uri, line, col);
    json = build_jsonrpc_request(self, "textDocument/definition", params);
    send_to_bash_ls(self, json);
    g_free(json);

    response = read_from_bash_ls(self);
    result = parse_response_result(response);
    g_free(response);

    return result;
}

/* ------------------------------------------------------------------ */
/* BaconLspBackend interface: start / stop                             */
/* ------------------------------------------------------------------ */

static gboolean
bash_backend_start(BaconLspBackend  *backend,
                   const gchar      *workspace_root,
                   GError          **error)
{
    return start_bash_ls(BACON_LSP_BASH_BACKEND(backend),
                         workspace_root, error);
}

static void
bash_backend_stop(BaconLspBackend *backend)
{
    stop_bash_ls(BACON_LSP_BASH_BACKEND(backend));
}

/* ------------------------------------------------------------------ */
/* Region-based sync (public API)                                      */
/* ------------------------------------------------------------------ */

void
bacon_lsp_bash_backend_sync_regions(BaconLspBashBackend *self,
                                    const gchar         *uri,
                                    GSList              *shell_regions,
                                    gint                 version)
{
    BaconBashVirtualDoc *vdoc;
    gchar *virt_text;
    JsonBuilder *b;
    JsonNode *params;
    gchar *json;

    g_return_if_fail(BACON_IS_LSP_BASH_BACKEND(self));

    if (!self->running)
        return;

    /* Get or create virtual doc state */
    vdoc = g_hash_table_lookup(self->uri_state, uri);
    if (vdoc == NULL) {
        vdoc = bash_virtual_doc_new();
        g_hash_table_insert(self->uri_state, g_strdup(uri), vdoc);
    }
    vdoc->version = version;

    /*
     * Build virtual .sh content.  We need the full document text to
     * know how many lines to emit.  Reconstruct from regions: shell
     * region lines keep their text, everything else becomes blank.
     * The caller provides shell_regions which know their start/end
     * lines, so we find the max line and build accordingly.
     */
    {
        GSList *l;
        guint   max_line;
        guint   i;
        GPtrArray *line_array;

        /* Find maximum line number */
        max_line = 0;
        for (l = shell_regions; l != NULL; l = l->next) {
            BaconLspRegion *r = l->data;
            if (r->language == BACON_LSP_LANG_SHELL && r->end_line > max_line)
                max_line = r->end_line;
        }

        /* Build array of lines, all blank initially */
        line_array = g_ptr_array_new_with_free_func(g_free);
        for (i = 0; i <= max_line; i++)
            g_ptr_array_add(line_array, g_strdup(""));

        /* Fill in shell region lines */
        for (l = shell_regions; l != NULL; l = l->next) {
            BaconLspRegion *r = l->data;
            gchar **region_lines;
            guint   j;
            guint   line_idx;

            if (r->language != BACON_LSP_LANG_SHELL)
                continue;

            region_lines = g_strsplit(r->text, "\n", -1);
            if (region_lines == NULL)
                continue;

            line_idx = r->start_line;
            for (j = 0; region_lines[j] != NULL && line_idx <= max_line; j++, line_idx++) {
                g_free(line_array->pdata[line_idx]);
                line_array->pdata[line_idx] = g_strdup(region_lines[j]);
            }
            g_strfreev(region_lines);
        }

        /* Join into single string */
        {
            GString *joined;

            joined = g_string_new(NULL);
            for (i = 0; i < line_array->len; i++) {
                if (i > 0)
                    g_string_append_c(joined, '\n');
                g_string_append(joined, (const gchar *)line_array->pdata[i]);
            }
            virt_text = g_string_free(joined, FALSE);
        }
        g_ptr_array_unref(line_array);
    }

    g_free(vdoc->virt_text);
    vdoc->virt_text = g_strdup(virt_text);

    /* Send to bash-language-server */
    b = json_builder_new();
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "textDocument");
    json_builder_begin_object(b);
    json_builder_set_member_name(b, "uri");
    json_builder_add_string_value(b, uri);

    if (!vdoc->opened) {
        json_builder_set_member_name(b, "languageId");
        json_builder_add_string_value(b, "shellscript");
        json_builder_set_member_name(b, "version");
        json_builder_add_int_value(b, vdoc->version);
        json_builder_set_member_name(b, "text");
        json_builder_add_string_value(b, virt_text);
        json_builder_end_object(b);
        json_builder_end_object(b);

        params = json_builder_get_root(b);
        json = build_jsonrpc_notification("textDocument/didOpen", params);
        send_to_bash_ls(self, json);
        g_free(json);

        vdoc->opened = TRUE;
    } else {
        json_builder_set_member_name(b, "version");
        json_builder_add_int_value(b, vdoc->version);
        json_builder_end_object(b);

        json_builder_set_member_name(b, "contentChanges");
        json_builder_begin_array(b);
        json_builder_begin_object(b);
        json_builder_set_member_name(b, "text");
        json_builder_add_string_value(b, virt_text);
        json_builder_end_object(b);
        json_builder_end_array(b);
        json_builder_end_object(b);

        params = json_builder_get_root(b);
        json = build_jsonrpc_notification("textDocument/didChange", params);
        send_to_bash_ls(self, json);
        g_free(json);
    }

    g_object_unref(b);
    g_free(virt_text);
}

/* ------------------------------------------------------------------ */
/* GObject boilerplate                                                 */
/* ------------------------------------------------------------------ */

static void
bacon_lsp_bash_backend_dispose(GObject *object)
{
    BaconLspBashBackend *self = BACON_LSP_BASH_BACKEND(object);

    stop_bash_ls(self);

    g_clear_pointer(&self->uri_state, g_hash_table_unref);

    G_OBJECT_CLASS(bacon_lsp_bash_backend_parent_class)->dispose(object);
}

static void
bacon_lsp_bash_backend_class_init(BaconLspBashBackendClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);

    object_class->dispose = bacon_lsp_bash_backend_dispose;
}

static void
bacon_lsp_bash_backend_init(BaconLspBashBackend *self)
{
    self->proc = NULL;
    self->bash_stdin = NULL;
    self->bash_stdout = NULL;
    self->bash_data_stream = NULL;
    self->uri_state = g_hash_table_new_full(g_str_hash, g_str_equal,
                                             g_free,
                                             (GDestroyNotify)bash_virtual_doc_free);
    self->next_id = 1;
    self->running = FALSE;
}

static void
bacon_lsp_bash_backend_iface_init(BaconLspBackendInterface *iface)
{
    iface->start      = bash_backend_start;
    iface->stop       = bash_backend_stop;
    iface->sync       = bash_backend_sync;
    iface->close      = bash_backend_close;
    iface->completion = bash_backend_completion;
    iface->hover      = bash_backend_hover;
    iface->definition = bash_backend_definition;
}

BaconLspBashBackend *
bacon_lsp_bash_backend_new(void)
{
    return g_object_new(BACON_TYPE_LSP_BASH_BACKEND, NULL);
}

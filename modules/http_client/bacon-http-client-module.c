/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-http-client-module.c - Built-in HTTP client using libsoup3
 *
 * This module implements BaconCommandInterceptor and BaconCompletionProvider
 * to provide an `http` builtin for making HTTP requests.  Uses libsoup-3.0
 * for networking and json-glib for pretty-printing JSON responses.
 *
 * The SoupSession is lazily initialized and reused across requests for
 * connection keep-alive and cookie persistence.
 */

#define BACON_COMPILATION
#include "bacon-http-client-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <stdio.h>
#include <libsoup/soup.h>
#include <json-glib/json-glib.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconHttpClientModule
{
	BaconModule   parent_instance;

	SoupSession  *session;   /* lazily initialized, reused */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_http_client_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_http_client_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconHttpClientModule, bacon_http_client_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          bacon_http_client_module_command_interceptor_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_http_client_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * ensure_session:
 *
 * Lazily creates the SoupSession with sensible defaults.
 */
static SoupSession *
ensure_session(BaconHttpClientModule *self)
{
	if (self->session == NULL)
	{
		self->session = soup_session_new_with_options(
		    "user-agent", "BaconShell/1.0",
		    "timeout", 30,
		    NULL);
	}
	return self->session;
}

/*
 * is_json_content_type:
 *
 * Returns TRUE if the content-type header indicates JSON.
 */
static gboolean
is_json_content_type(const gchar *content_type)
{
	if (content_type == NULL)
		return FALSE;

	return (g_strstr_len(content_type, -1, "application/json") != NULL ||
	        g_strstr_len(content_type, -1, "+json") != NULL);
}

/*
 * pretty_print_json:
 *
 * Attempts to parse and pretty-print a JSON string.  Returns a
 * newly-allocated pretty string, or NULL if parsing fails.
 */
static gchar *
pretty_print_json(const gchar *data, gsize len)
{
	JsonParser *parser;
	JsonGenerator *gen;
	JsonNode *root;
	gchar *pretty;

	parser = json_parser_new();
	if (!json_parser_load_from_data(parser, data, (gssize)len, NULL))
	{
		g_object_unref(parser);
		return NULL;
	}

	root = json_parser_get_root(parser);
	if (root == NULL)
	{
		g_object_unref(parser);
		return NULL;
	}

	gen = json_generator_new();
	json_generator_set_pretty(gen, TRUE);
	json_generator_set_indent(gen, 2);
	json_generator_set_root(gen, root);

	pretty = json_generator_to_data(gen, NULL);

	g_object_unref(gen);
	g_object_unref(parser);

	return pretty;
}

/*
 * print_response_headers:
 *
 * Prints all response headers to stdout (verbose mode).
 */
static void
print_response_headers(SoupMessageHeaders *headers)
{
	SoupMessageHeadersIter iter;
	const gchar *name;
	const gchar *value;

	soup_message_headers_iter_init(&iter, headers);
	while (soup_message_headers_iter_next(&iter, &name, &value))
		g_print("< %s: %s\n", name, value);
	g_print("\n");
}

/*
 * parse_header_arg:
 *
 * Parses "Key:Value" into separate key and value strings.
 * Returns TRUE on success.
 */
static gboolean
parse_header_arg(const gchar *arg, gchar **out_key, gchar **out_value)
{
	const gchar *colon;

	colon = strchr(arg, ':');
	if (colon == NULL || colon == arg)
		return FALSE;

	*out_key = g_strndup(arg, (gsize)(colon - arg));
	*out_value = g_strdup(colon + 1);
	g_strstrip(*out_value);

	return TRUE;
}

/* ── request execution ─────────────────────────────────────────────── */

typedef struct _HttpRequest HttpRequest;

struct _HttpRequest
{
	const gchar *method;         /* HTTP method */
	const gchar *url;            /* request URL */
	const gchar *body;           /* request body (or NULL) */
	const gchar *output_file;    /* save body to file (or NULL) */
	GPtrArray   *headers;        /* array of "Key:Value" strings */
	gboolean     json_mode;      /* set Content-Type to application/json */
	gboolean     verbose;        /* print response headers */
	gboolean     head_only;      /* HEAD request — only show headers */
};

static gint
execute_request(BaconHttpClientModule *self, HttpRequest *req)
{
	SoupSession *session;
	SoupMessage *msg;
	GBytes *response_body;
	SoupMessageHeaders *resp_headers;
	SoupStatus status;
	GError *err = NULL;
	const gchar *content_type;
	const gchar *data;
	gsize data_len;
	guint i;

	session = ensure_session(self);

	msg = soup_message_new(req->method, req->url);
	if (msg == NULL)
	{
		g_printerr("http: invalid URL '%s'\n", req->url);
		return 1;
	}

	/* add custom headers */
	if (req->headers != NULL)
	{
		SoupMessageHeaders *req_headers;

		req_headers = soup_message_get_request_headers(msg);
		for (i = 0; i < req->headers->len; i++)
		{
			gchar *key = NULL;
			gchar *value = NULL;
			const gchar *hdr;

			hdr = g_ptr_array_index(req->headers, i);
			if (parse_header_arg(hdr, &key, &value))
			{
				soup_message_headers_append(req_headers, key, value);
				g_free(key);
				g_free(value);
			}
		}
	}

	/* set request body */
	if (req->body != NULL)
	{
		const gchar *ctype;

		if (req->json_mode)
			ctype = "application/json";
		else
			ctype = "application/x-www-form-urlencoded";

		soup_message_set_request_body_from_bytes(
		    msg, ctype,
		    g_bytes_new_static(req->body, strlen(req->body)));
	}
	else if (req->json_mode)
	{
		/* --json without --data: set accept header */
		SoupMessageHeaders *req_headers;

		req_headers = soup_message_get_request_headers(msg);
		soup_message_headers_append(req_headers,
		                            "Accept", "application/json");
	}

	/* send the request synchronously */
	response_body = soup_session_send_and_read(session, msg, NULL, &err);
	if (err != NULL)
	{
		g_printerr("http: request failed: %s\n", err->message);
		g_error_free(err);
		g_object_unref(msg);
		return 1;
	}

	status = soup_message_get_status(msg);
	resp_headers = soup_message_get_response_headers(msg);

	/* print status line */
	g_print("HTTP %u %s\n",
	        (guint)status,
	        soup_message_get_reason_phrase(msg));

	/* print headers in verbose mode or HEAD requests */
	if (req->verbose || req->head_only)
		print_response_headers(resp_headers);

	/* for HEAD requests, we're done */
	if (req->head_only)
	{
		if (response_body != NULL)
			g_bytes_unref(response_body);
		g_object_unref(msg);
		return (status >= 200 && status < 400) ? 0 : 1;
	}

	if (response_body == NULL)
	{
		g_object_unref(msg);
		return (status >= 200 && status < 400) ? 0 : 1;
	}

	data = g_bytes_get_data(response_body, &data_len);

	/* save to file if --output was given */
	if (req->output_file != NULL)
	{
		GError *file_err = NULL;

		if (g_file_set_contents(req->output_file, data, (gssize)data_len,
		                        &file_err))
		{
			g_print("Saved %zu bytes to %s\n",
			        (size_t)data_len, req->output_file);
		}
		else
		{
			g_printerr("http: failed to write '%s': %s\n",
			           req->output_file, file_err->message);
			g_error_free(file_err);
		}

		g_bytes_unref(response_body);
		g_object_unref(msg);
		return (status >= 200 && status < 400) ? 0 : 1;
	}

	/* print body to stdout */
	if (data_len > 0)
	{
		content_type = soup_message_headers_get_content_type(
		    resp_headers, NULL);

		if (is_json_content_type(content_type))
		{
			gchar *pretty;

			pretty = pretty_print_json(data, data_len);
			if (pretty != NULL)
			{
				g_print("%s\n", pretty);
				g_free(pretty);
			}
			else
			{
				/* fallback: print raw */
				fwrite(data, 1, data_len, stdout);
				g_print("\n");
			}
		}
		else
		{
			fwrite(data, 1, data_len, stdout);
			/* add newline if body doesn't end with one */
			if (data_len > 0 && data[data_len - 1] != '\n')
				g_print("\n");
		}
	}

	g_bytes_unref(response_body);
	g_object_unref(msg);
	return (status >= 200 && status < 400) ? 0 : 1;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_http_client_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_http_client_module_deactivate(BaconModule *module)
{
	BaconHttpClientModule *self = BACON_HTTP_CLIENT_MODULE(module);

	g_clear_object(&self->session);
}

static const gchar *
bacon_http_client_module_get_name(BaconModule *module)
{
	(void)module;
	return "http_client";
}

static const gchar *
bacon_http_client_module_get_description(BaconModule *module)
{
	(void)module;
	return "Built-in HTTP client for making web requests";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_http_client_module_intercept_command(BaconCommandInterceptor *interceptor,
                                            gpointer                pipeline,
                                            gint                   *exit_code)
{
	BaconHttpClientModule *self = BACON_HTTP_CLIENT_MODULE(interceptor);
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	const gchar *method_str;
	HttpRequest req;
	guint i;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "http") != 0)
		return FALSE;

	/* http --help / http -h */
	if (argv->len >= 2)
	{
		const gchar *arg1 = g_ptr_array_index(argv, 1);

		if (strcmp(arg1, "--help") == 0 || strcmp(arg1, "-h") == 0)
		{
			g_print("http - built-in HTTP client\n"
			        "\n"
			        "Usage:\n"
			        "  http GET URL [OPTIONS]               GET request\n"
			        "  http POST URL [OPTIONS]              POST request\n"
			        "  http PUT URL [OPTIONS]               PUT request\n"
			        "  http DELETE URL [OPTIONS]            DELETE request\n"
			        "  http HEAD URL                        HEAD request (headers only)\n"
			        "  http download URL [--output FILE]    Download file\n"
			        "  http --help                          Show this help\n"
			        "\n"
			        "Options:\n"
			        "  --header Key:Value   Add a request header (repeatable)\n"
			        "  --data BODY          Set the request body\n"
			        "  --json               Set Content-Type to application/json\n"
			        "  --output FILE        Save response body to file\n"
			        "  -v, --verbose        Print response headers\n"
			        "\n"
			        "Examples:\n"
			        "  http GET https://api.example.com/users\n"
			        "  http POST https://api.example.com/users --json --data '{\"name\":\"test\"}'\n"
			        "  http GET https://example.com -v --header \"Authorization:Bearer tok123\"\n"
			        "  http download https://example.com/file.tar.gz --output file.tar.gz\n"
			        "\n"
			        "JSON responses are automatically detected and pretty-printed.\n");
			*exit_code = 0;
			return TRUE;
		}
	}

	if (argv->len < 3)
	{
		g_printerr("Usage: http METHOD URL [OPTIONS]\n"
		           "Try 'http --help' for more information.\n");
		*exit_code = 1;
		return TRUE;
	}

	/* parse method and URL */
	method_str = g_ptr_array_index(argv, 1);

	memset(&req, 0, sizeof(req));
	req.headers = g_ptr_array_new_with_free_func(g_free);

	if (g_ascii_strcasecmp(method_str, "GET") == 0)
	{
		req.method = SOUP_METHOD_GET;
		req.url = g_ptr_array_index(argv, 2);
	}
	else if (g_ascii_strcasecmp(method_str, "POST") == 0)
	{
		req.method = SOUP_METHOD_POST;
		req.url = g_ptr_array_index(argv, 2);
	}
	else if (g_ascii_strcasecmp(method_str, "PUT") == 0)
	{
		req.method = SOUP_METHOD_PUT;
		req.url = g_ptr_array_index(argv, 2);
	}
	else if (g_ascii_strcasecmp(method_str, "DELETE") == 0)
	{
		req.method = SOUP_METHOD_DELETE;
		req.url = g_ptr_array_index(argv, 2);
	}
	else if (g_ascii_strcasecmp(method_str, "HEAD") == 0)
	{
		req.method = SOUP_METHOD_HEAD;
		req.url = g_ptr_array_index(argv, 2);
		req.head_only = TRUE;
		req.verbose = TRUE;  /* HEAD always shows headers */
	}
	else if (g_ascii_strcasecmp(method_str, "download") == 0)
	{
		req.method = SOUP_METHOD_GET;
		req.url = g_ptr_array_index(argv, 2);
		/* default output filename from URL if --output not given */
	}
	else
	{
		g_printerr("http: unknown method '%s'\n"
		           "Valid methods: GET, POST, PUT, DELETE, HEAD, download\n",
		           method_str);
		g_ptr_array_unref(req.headers);
		*exit_code = 1;
		return TRUE;
	}

	/* parse remaining options */
	for (i = 3; i < argv->len; i++)
	{
		const gchar *arg = g_ptr_array_index(argv, i);

		if (strcmp(arg, "--header") == 0)
		{
			if (i + 1 >= argv->len)
			{
				g_printerr("http: --header requires a Key:Value argument\n");
				g_ptr_array_unref(req.headers);
				*exit_code = 1;
				return TRUE;
			}
			i++;
			g_ptr_array_add(req.headers,
			                g_strdup(g_ptr_array_index(argv, i)));
		}
		else if (strcmp(arg, "--data") == 0)
		{
			if (i + 1 >= argv->len)
			{
				g_printerr("http: --data requires a BODY argument\n");
				g_ptr_array_unref(req.headers);
				*exit_code = 1;
				return TRUE;
			}
			i++;
			req.body = g_ptr_array_index(argv, i);
		}
		else if (strcmp(arg, "--json") == 0)
		{
			req.json_mode = TRUE;
		}
		else if (strcmp(arg, "--output") == 0)
		{
			if (i + 1 >= argv->len)
			{
				g_printerr("http: --output requires a FILE argument\n");
				g_ptr_array_unref(req.headers);
				*exit_code = 1;
				return TRUE;
			}
			i++;
			req.output_file = g_ptr_array_index(argv, i);
		}
		else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0)
		{
			req.verbose = TRUE;
		}
		else
		{
			g_printerr("http: unknown option '%s'\n", arg);
			g_ptr_array_unref(req.headers);
			*exit_code = 1;
			return TRUE;
		}
	}

	/* for download without explicit --output, derive filename from URL */
	if (g_ascii_strcasecmp(method_str, "download") == 0 &&
	    req.output_file == NULL)
	{
		const gchar *slash;

		slash = strrchr(req.url, '/');
		if (slash != NULL && slash[1] != '\0')
			req.output_file = slash + 1;
		else
			req.output_file = "download";
	}

	*exit_code = execute_request(self, &req);

	g_ptr_array_unref(req.headers);

	return TRUE;
}

static void
bacon_http_client_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_http_client_module_intercept_command;
}

/* ── BaconCompletionProvider ───────────────────────────────────────── */

static GPtrArray *
bacon_http_client_module_complete(BaconCompletionProvider *provider,
                                   const gchar             *line,
                                   guint                    cursor_pos)
{
	GPtrArray *results;
	const gchar *trimmed;
	const gchar *after_http;
	const gchar *last_space;
	const gchar *prefix;
	gsize prefix_len;
	guint i;

	static const gchar *methods[] = {
		"GET", "POST", "PUT", "DELETE", "HEAD", "download", NULL
	};

	static const gchar *options[] = {
		"--header", "--data", "--json", "--output", "--verbose", "--help", NULL
	};

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* skip leading whitespace */
	trimmed = line;
	while (*trimmed == ' ' || *trimmed == '\t')
		trimmed++;

	if (*trimmed == '\0')
		return NULL;

	/* complete the command name itself */
	if (g_str_has_prefix("http", trimmed) && strchr(trimmed, ' ') == NULL)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("http"));
		return results;
	}

	/* after "http ", complete method or options */
	if (!g_str_has_prefix(trimmed, "http "))
		return NULL;

	after_http = trimmed + 5;

	/* find the last token being typed */
	last_space = strrchr(after_http, ' ');
	if (last_space != NULL)
		prefix = last_space + 1;
	else
		prefix = after_http;

	prefix_len = strlen(prefix);

	/* if this is the first argument, complete methods */
	if (strchr(after_http, ' ') == NULL)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		for (i = 0; methods[i] != NULL; i++)
		{
			if (prefix_len == 0 ||
			    g_ascii_strncasecmp(methods[i], prefix, prefix_len) == 0)
				g_ptr_array_add(results, g_strdup(methods[i]));
		}
		if (results->len == 0)
		{
			g_ptr_array_unref(results);
			return NULL;
		}
		return results;
	}

	/* for subsequent arguments, complete options starting with -- */
	if (prefix[0] != '-')
		return NULL;

	results = g_ptr_array_new_with_free_func(g_free);
	for (i = 0; options[i] != NULL; i++)
	{
		if (prefix_len == 0 || g_str_has_prefix(options[i], prefix))
			g_ptr_array_add(results, g_strdup(options[i]));
	}

	if (results->len == 0)
	{
		g_ptr_array_unref(results);
		return NULL;
	}

	return results;
}

static void
bacon_http_client_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_http_client_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_http_client_module_finalize(GObject *object)
{
	BaconHttpClientModule *self = BACON_HTTP_CLIENT_MODULE(object);

	g_clear_object(&self->session);

	G_OBJECT_CLASS(bacon_http_client_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_http_client_module_class_init(BaconHttpClientModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_http_client_module_finalize;

	module_class->activate        = bacon_http_client_module_activate;
	module_class->deactivate      = bacon_http_client_module_deactivate;
	module_class->get_name        = bacon_http_client_module_get_name;
	module_class->get_description = bacon_http_client_module_get_description;
}

static void
bacon_http_client_module_init(BaconHttpClientModule *self)
{
	self->session = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_HTTP_CLIENT_MODULE;
}

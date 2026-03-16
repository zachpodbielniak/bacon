/*
 * main.c - bacon-language-server entry point
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib.h>
#include <stdio.h>
#include <string.h>
#include "bacon-lsp-server.h"

static gboolean opt_version = FALSE;
static gboolean opt_help    = FALSE;

static GOptionEntry entries[] = {
    { "version", 'v', 0, G_OPTION_ARG_NONE, &opt_version,
      "Show version and exit", NULL },
    { "help", 'h', 0, G_OPTION_ARG_NONE, &opt_help,
      "Show help and exit", NULL },
    { NULL }
};

int
main(int argc, char **argv)
{
    GOptionContext *ctx;
    GError *error;
    BaconLspServer *server;
    gint ret;

    ctx = g_option_context_new("- bacon language server");
    g_option_context_add_main_entries(ctx, entries, NULL);
    g_option_context_set_help_enabled(ctx, FALSE);

    error = NULL;
    if (!g_option_context_parse(ctx, &argc, &argv, &error)) {
        g_printerr("Error: %s\n", error->message);
        g_error_free(error);
        g_option_context_free(ctx);
        return 1;
    }
    g_option_context_free(ctx);

    if (opt_help) {
        g_print("Usage: bacon-language-server [OPTIONS]\n\n"
                "bacon Language Server Protocol implementation.\n"
                "Communicates via JSON-RPC 2.0 over stdin/stdout.\n\n"
                "Options:\n"
                "  -v, --version    Show version and exit\n"
                "  -h, --help       Show help and exit\n\n"
                "Delegates C code regions to clangd and shell\n"
                "regions to bash-language-server.\n");
        return 0;
    }

    if (opt_version) {
        g_print("bacon-language-server 0.1.0\n");
        return 0;
    }

    server = bacon_lsp_server_new();
    ret = bacon_lsp_server_run(server);
    g_object_unref(server);

    return ret;
}

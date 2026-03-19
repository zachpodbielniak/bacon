/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-gobject-inspector-module.c - GObject introspection helper
 *
 * This module extends BaconModule and implements:
 *   - BaconCommandInterceptor:  intercepts "inspect TYPE_NAME"
 *   - BaconCompletionProvider:   tab-completes "inspect" and type names
 *
 * Uses the GType system to look up types by name and pretty-print:
 *   - Type hierarchy (parent chain)
 *   - Properties (name, type, flags)
 *   - Signals (name, return type, parameter types)
 */

#define BACON_COMPILATION
#include "bacon-gobject-inspector-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconGobjectInspectorModule
{
	BaconModule  parent_instance;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_gobject_inspector_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_gobject_inspector_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconGobjectInspectorModule, bacon_gobject_inspector_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
	                      bacon_gobject_inspector_module_command_interceptor_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_gobject_inspector_module_completion_provider_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * print_type_hierarchy:
 *
 * Prints the GType inheritance chain from the type up to GObject.
 */
static void
print_type_hierarchy(GType type)
{
	GType current;
	GPtrArray *chain;
	gint i;

	chain = g_ptr_array_new();
	current = type;

	while (current != 0)
	{
		g_ptr_array_add(chain, (gpointer)g_type_name(current));
		current = g_type_parent(current);
	}

	g_print("\n  Type Hierarchy:\n");
	for (i = (gint)chain->len - 1; i >= 0; i--)
	{
		gint depth = (gint)chain->len - 1 - i;
		gint j;
		g_print("    ");
		for (j = 0; j < depth; j++)
			g_print("  ");
		if (depth > 0)
			g_print("-> ");
		g_print("%s\n", (const gchar *)g_ptr_array_index(chain, (guint)i));
	}

	g_ptr_array_unref(chain);
}

/*
 * print_properties:
 *
 * Lists all GObject properties for the given class.
 */
static void
print_properties(GType type)
{
	GObjectClass *klass;
	GParamSpec **pspecs;
	guint n_props;
	guint i;

	klass = g_type_class_ref(type);
	if (klass == NULL)
		return;

	pspecs = g_object_class_list_properties(klass, &n_props);

	if (n_props > 0)
	{
		g_print("\n  Properties (%u):\n", n_props);
		for (i = 0; i < n_props; i++)
		{
			GParamSpec *ps = pspecs[i];
			const gchar *flags_str;

			if (ps->flags & G_PARAM_READWRITE)
				flags_str = "rw";
			else if (ps->flags & G_PARAM_READABLE)
				flags_str = "ro";
			else if (ps->flags & G_PARAM_WRITABLE)
				flags_str = "wo";
			else
				flags_str = "--";

			g_print("    %-30s  %-20s  [%s]",
			        g_param_spec_get_name(ps),
			        g_type_name(ps->value_type),
			        flags_str);

			if (ps->flags & G_PARAM_CONSTRUCT_ONLY)
				g_print("  construct-only");

			g_print("\n");
		}
	}
	else
	{
		g_print("\n  Properties: (none)\n");
	}

	g_free(pspecs);
	g_type_class_unref(klass);
}

/*
 * print_signals:
 *
 * Lists all GObject signals for the given type.
 */
static void
print_signals(GType type)
{
	guint *signal_ids;
	guint  n_signals;
	guint  i;

	signal_ids = g_signal_list_ids(type, &n_signals);

	if (n_signals > 0)
	{
		g_print("\n  Signals (%u):\n", n_signals);
		for (i = 0; i < n_signals; i++)
		{
			GSignalQuery query;
			guint j;

			g_signal_query(signal_ids[i], &query);

			g_print("    %s(", query.signal_name);

			for (j = 0; j < query.n_params; j++)
			{
				if (j > 0)
					g_print(", ");
				g_print("%s", g_type_name(query.param_types[j] & ~G_SIGNAL_TYPE_STATIC_SCOPE));
			}

			g_print(")");

			if (query.return_type != G_TYPE_NONE)
				g_print(" -> %s",
				        g_type_name(query.return_type & ~G_SIGNAL_TYPE_STATIC_SCOPE));

			g_print("\n");
		}
	}
	else
	{
		g_print("\n  Signals: (none)\n");
	}

	g_free(signal_ids);
}

/*
 * print_interfaces:
 *
 * Lists all GType interfaces implemented by the given type.
 */
static void
print_interfaces(GType type)
{
	GType *ifaces;
	guint  n_ifaces;
	guint  i;

	ifaces = g_type_interfaces(type, &n_ifaces);

	if (n_ifaces > 0)
	{
		g_print("\n  Interfaces (%u):\n", n_ifaces);
		for (i = 0; i < n_ifaces; i++)
			g_print("    %s\n", g_type_name(ifaces[i]));
	}
	else
	{
		g_print("\n  Interfaces: (none)\n");
	}

	g_free(ifaces);
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_gobject_inspector_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_gobject_inspector_module_deactivate(BaconModule *module)
{
	(void)module;
}

static const gchar *
bacon_gobject_inspector_module_get_name(BaconModule *module)
{
	(void)module;
	return "gobject_inspector";
}

static const gchar *
bacon_gobject_inspector_module_get_description(BaconModule *module)
{
	(void)module;
	return "GObject type introspection (inspect TYPE_NAME)";
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_gobject_inspector_module_intercept_command(BaconCommandInterceptor *interceptor,
                                                  gpointer                pipeline,
                                                  gint                   *exit_code)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	const gchar *type_name;
	GType type;

	(void)interceptor;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (strcmp(cmd, "inspect") != 0)
		return FALSE;

	/* check for --help / -h in any argument position */
	{
		guint i;
		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0)
			{
				g_print("inspect - GObject type introspection\n"
				        "\n"
				        "Usage:\n"
				        "  inspect TYPE_NAME       Inspect a registered GType\n"
				        "  inspect --help          Show this help\n"
				        "\n"
				        "Examples:\n"
				        "  inspect BaconShell\n"
				        "  inspect BaconPipeline\n"
				        "  inspect GtkWidget\n"
				        "  inspect GObject\n"
				        "\n"
				        "Shows type hierarchy, interfaces, properties (with type and\n"
				        "read/write flags), and signals for any GType registered in the\n"
				        "current process.\n");
				*exit_code = 0;
				return TRUE;
			}
		}
	}

	if (argv->len < 2)
	{
		g_print("Usage: inspect TYPE_NAME\n");
		g_print("Example: inspect GtkWidget\n");
		*exit_code = 1;
		return TRUE;
	}

	type_name = g_ptr_array_index(argv, 1);
	type = g_type_from_name(type_name);

	if (type == G_TYPE_INVALID)
	{
		g_printerr("inspect: type '%s' not found\n", type_name);
		g_printerr("Note: the type must be registered in the current process.\n");
		*exit_code = 1;
		return TRUE;
	}

	g_print("Inspecting: %s (GType %" G_GSIZE_FORMAT ")\n",
	        g_type_name(type), type);

	print_type_hierarchy(type);
	print_interfaces(type);

	/* properties and signals only apply to GObject-derived types */
	if (g_type_is_a(type, G_TYPE_OBJECT))
	{
		print_properties(type);
		print_signals(type);
	}

	g_print("\n");

	*exit_code = 0;
	return TRUE;
}

static void
bacon_gobject_inspector_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_gobject_inspector_module_intercept_command;
}

/* ── BaconCompletionProvider ──────────────────────────────────────── */

static const gchar *known_types[] = {
	"BaconShell",
	"BaconPipeline",
	"BaconPipelineStage",
	"BaconModule",
	"BaconModuleManager",
	"BaconEnvironment",
	"BaconHistory",
	"BaconConfig",
	"BaconParser",
	"GObject",
	"GApplication",
	NULL
};

static GPtrArray *
bacon_gobject_inspector_module_complete(BaconCompletionProvider *provider,
                                         const gchar            *line,
                                         guint                   cursor_pos)
{
	GPtrArray   *results;
	const gchar *prefix;
	gsize        prefix_len;
	gsize        i;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* complete the command name itself: "inspec" -> "inspect" */
	if (g_str_has_prefix("inspect", line) && strlen(line) <= 7)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("inspect"));
		return results;
	}

	/* complete type names after "inspect " */
	if (!g_str_has_prefix(line, "inspect "))
		return NULL;

	prefix     = line + 8;  /* skip "inspect " */
	prefix_len = strlen(prefix);

	results = g_ptr_array_new_with_free_func(g_free);

	for (i = 0; known_types[i] != NULL; i++)
	{
		if (prefix_len == 0 ||
		    g_str_has_prefix(known_types[i], prefix))
		{
			g_ptr_array_add(results, g_strdup(known_types[i]));
		}
	}

	if (results->len == 0)
	{
		g_ptr_array_unref(results);
		return NULL;
	}

	return results;
}

static void
bacon_gobject_inspector_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_gobject_inspector_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_gobject_inspector_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_gobject_inspector_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_gobject_inspector_module_class_init(BaconGobjectInspectorModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_gobject_inspector_module_finalize;

	module_class->activate        = bacon_gobject_inspector_module_activate;
	module_class->deactivate      = bacon_gobject_inspector_module_deactivate;
	module_class->get_name        = bacon_gobject_inspector_module_get_name;
	module_class->get_description = bacon_gobject_inspector_module_get_description;
}

static void
bacon_gobject_inspector_module_init(BaconGobjectInspectorModule *self)
{
	(void)self;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_GOBJECT_INSPECTOR_MODULE;
}

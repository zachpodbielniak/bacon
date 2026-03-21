/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-gobject-inspector-module.c - GObject introspection helper
 *
 * This module extends BaconModule and implements:
 *   - BaconCommandInterceptor:  intercepts "inspect TYPE_NAME" and "gi ..."
 *   - BaconCompletionProvider:  tab-completes both commands
 *
 * "inspect" uses the runtime GType system to look up types by name.
 * "gi" uses libgirepository (GIRepository 2.0) to query typelibs:
 *   gi list [NAMESPACE]          — list loaded namespaces or contents
 *   gi info NAMESPACE.Name       — detailed info about a type/function
 *   gi require NAMESPACE [VER]   — load a typelib
 *   gi call NAMESPACE.func(args) — invoke a GI-annotated function
 *   gi --help / gi -h            — help text
 */

#define BACON_COMPILATION
#include "bacon-gobject-inspector-module.h"
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <girepository/girepository.h>
#include <string.h>
#include <stdlib.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconGobjectInspectorModule
{
	BaconModule   parent_instance;
	GIRepository *gi_repo;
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

/* ═══════════════════════════════════════════════════════════════════
 *  INSPECT helpers (existing GType-based introspection)
 * ═══════════════════════════════════════════════════════════════════ */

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

/* ═══════════════════════════════════════════════════════════════════
 *  GI helpers — libgirepository-2.0
 * ═══════════════════════════════════════════════════════════════════ */

/*
 * ensure_repo:
 *
 * Returns the module's GIRepository, creating it on first use.
 */
static GIRepository *
ensure_repo(BaconGobjectInspectorModule *self)
{
	if (self->gi_repo == NULL)
		self->gi_repo = gi_repository_new();
	return self->gi_repo;
}

/*
 * gi_type_info_to_string:
 *
 * Returns a human-readable string for a GITypeInfo.  Caller must g_free().
 */
static gchar *
gi_type_info_to_string(GITypeInfo *ti)
{
	GITypeTag tag;

	tag = gi_type_info_get_tag(ti);

	if (tag == GI_TYPE_TAG_INTERFACE)
	{
		GIBaseInfo *iface;
		gchar *result;

		iface = gi_type_info_get_interface(ti);
		result = g_strdup_printf("%s.%s",
		                         gi_base_info_get_namespace(iface),
		                         gi_base_info_get_name(iface));
		g_object_unref(iface);
		return result;
	}

	if (tag == GI_TYPE_TAG_ARRAY)
	{
		GITypeInfo *param;
		gchar *inner;
		gchar *result;

		param = gi_type_info_get_param_type(ti, 0);
		if (param != NULL)
		{
			inner = gi_type_info_to_string(param);
			result = g_strdup_printf("Array<%s>", inner);
			g_free(inner);
			g_object_unref(param);
			return result;
		}
		return g_strdup("Array");
	}

	return g_strdup(gi_type_tag_to_string(tag));
}

/*
 * info_kind_name:
 *
 * Returns a short human-readable label for a GIBaseInfo subtype.
 */
static const gchar *
info_kind_name(GIBaseInfo *info)
{
	if (GI_IS_FUNCTION_INFO(info))
		return "function";
	if (GI_IS_OBJECT_INFO(info))
		return "object";
	if (GI_IS_INTERFACE_INFO(info))
		return "interface";
	if (GI_IS_STRUCT_INFO(info))
		return "struct";
	if (GI_IS_ENUM_INFO(info))
	{
		if (GI_IS_FLAGS_INFO(info))
			return "flags";
		return "enum";
	}
	if (GI_IS_CONSTANT_INFO(info))
		return "constant";
	if (GI_IS_UNION_INFO(info))
		return "union";
	if (GI_IS_CALLBACK_INFO(info))
		return "callback";
	return "info";
}

/*
 * print_callable_signature:
 *
 * Prints the argument list and return type for a callable info.
 */
static void
print_callable_signature(GICallableInfo *ci)
{
	unsigned int n_args;
	unsigned int i;
	GITypeInfo *ret;
	gchar *ret_str;

	n_args = gi_callable_info_get_n_args(ci);
	g_print("(");
	for (i = 0; i < n_args; i++)
	{
		GIArgInfo *ai;
		GITypeInfo *ti;
		GIDirection dir;
		gchar *type_str;

		ai = gi_callable_info_get_arg(ci, i);
		ti = gi_arg_info_get_type_info(ai);
		dir = gi_arg_info_get_direction(ai);
		type_str = gi_type_info_to_string(ti);

		if (i > 0)
			g_print(", ");

		if (dir == GI_DIRECTION_OUT)
			g_print("out ");
		else if (dir == GI_DIRECTION_INOUT)
			g_print("inout ");

		g_print("%s %s", type_str, gi_base_info_get_name(GI_BASE_INFO(ai)));

		g_free(type_str);
		g_object_unref(ti);
		g_object_unref(ai);
	}
	g_print(")");

	ret = gi_callable_info_get_return_type(ci);
	if (gi_type_info_get_tag(ret) != GI_TYPE_TAG_VOID)
	{
		ret_str = gi_type_info_to_string(ret);
		g_print(" -> %s", ret_str);
		g_free(ret_str);
	}
	g_object_unref(ret);
}

/*
 * gi_print_function_info:
 *
 * Pretty-prints a GIFunctionInfo.
 */
static void
gi_print_function_info(GIFunctionInfo *fi)
{
	GIFunctionInfoFlags flags;

	flags = gi_function_info_get_flags(fi);

	g_print("  Function: %s\n", gi_base_info_get_name(GI_BASE_INFO(fi)));
	g_print("  Symbol:   %s\n", gi_function_info_get_symbol(fi));

	if (flags & GI_FUNCTION_IS_METHOD)
		g_print("  [method]");
	if (flags & GI_FUNCTION_IS_CONSTRUCTOR)
		g_print("  [constructor]");
	if (flags & GI_FUNCTION_IS_GETTER)
		g_print("  [getter]");
	if (flags & GI_FUNCTION_IS_SETTER)
		g_print("  [setter]");
	if (flags & GI_FUNCTION_WRAPS_VFUNC)
		g_print("  [wraps-vfunc]");
	if (flags != 0)
		g_print("\n");

	g_print("  Signature: %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
	print_callable_signature(GI_CALLABLE_INFO(fi));
	g_print("\n");
}

/*
 * gi_print_object_info:
 *
 * Pretty-prints a GIObjectInfo.
 */
static void
gi_print_object_info(GIObjectInfo *oi)
{
	GIObjectInfo *parent;
	unsigned int n;
	unsigned int i;

	g_print("  Object: %s\n", gi_base_info_get_name(GI_BASE_INFO(oi)));
	g_print("  Type name: %s\n", gi_object_info_get_type_name(oi));

	if (gi_object_info_get_abstract(oi))
		g_print("  [abstract]\n");
	if (gi_object_info_get_final(oi))
		g_print("  [final]\n");

	parent = gi_object_info_get_parent(oi);
	if (parent != NULL)
	{
		g_print("  Parent: %s.%s\n",
		        gi_base_info_get_namespace(GI_BASE_INFO(parent)),
		        gi_base_info_get_name(GI_BASE_INFO(parent)));
		g_object_unref(parent);
	}

	/* interfaces */
	n = gi_object_info_get_n_interfaces(oi);
	if (n > 0)
	{
		g_print("  Interfaces (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIInterfaceInfo *ii = gi_object_info_get_interface(oi, i);
			g_print("    %s.%s\n",
			        gi_base_info_get_namespace(GI_BASE_INFO(ii)),
			        gi_base_info_get_name(GI_BASE_INFO(ii)));
			g_object_unref(ii);
		}
	}

	/* properties */
	n = gi_object_info_get_n_properties(oi);
	if (n > 0)
	{
		g_print("  Properties (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIPropertyInfo *pi = gi_object_info_get_property(oi, i);
			GITypeInfo *ti = gi_callable_info_get_return_type(GI_CALLABLE_INFO(pi));
			gchar *ts = gi_type_info_to_string(ti);
			g_print("    %-30s  %s\n",
			        gi_base_info_get_name(GI_BASE_INFO(pi)), ts);
			g_free(ts);
			g_object_unref(ti);
			g_object_unref(pi);
		}
	}

	/* methods */
	n = gi_object_info_get_n_methods(oi);
	if (n > 0)
	{
		g_print("  Methods (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFunctionInfo *fi = gi_object_info_get_method(oi, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
			print_callable_signature(GI_CALLABLE_INFO(fi));
			g_print("\n");
			g_object_unref(fi);
		}
	}

	/* signals */
	n = gi_object_info_get_n_signals(oi);
	if (n > 0)
	{
		g_print("  Signals (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GISignalInfo *si = gi_object_info_get_signal(oi, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(si)));
			print_callable_signature(GI_CALLABLE_INFO(si));
			g_print("\n");
			g_object_unref(si);
		}
	}
}

/*
 * gi_print_struct_info:
 *
 * Pretty-prints a GIStructInfo.
 */
static void
gi_print_struct_info(GIStructInfo *si)
{
	unsigned int n;
	unsigned int i;

	g_print("  Struct: %s\n", gi_base_info_get_name(GI_BASE_INFO(si)));
	g_print("  Size:   %zu bytes\n", gi_struct_info_get_size(si));

	n = gi_struct_info_get_n_fields(si);
	if (n > 0)
	{
		g_print("  Fields (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFieldInfo *fi = gi_struct_info_get_field(si, i);
			g_print("    %s\n", gi_base_info_get_name(GI_BASE_INFO(fi)));
			g_object_unref(fi);
		}
	}

	n = gi_struct_info_get_n_methods(si);
	if (n > 0)
	{
		g_print("  Methods (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFunctionInfo *fi = gi_struct_info_get_method(si, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
			print_callable_signature(GI_CALLABLE_INFO(fi));
			g_print("\n");
			g_object_unref(fi);
		}
	}
}

/*
 * gi_print_enum_info:
 *
 * Pretty-prints a GIEnumInfo (or GIFlagsInfo).
 */
static void
gi_print_enum_info(GIEnumInfo *ei)
{
	unsigned int n;
	unsigned int i;
	gboolean is_flags;

	is_flags = GI_IS_FLAGS_INFO(ei);

	g_print("  %s: %s\n", is_flags ? "Flags" : "Enum",
	        gi_base_info_get_name(GI_BASE_INFO(ei)));

	n = gi_enum_info_get_n_values(ei);
	if (n > 0)
	{
		g_print("  Values (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIValueInfo *vi = gi_enum_info_get_value(ei, i);
			g_print("    %-40s = %" G_GINT64_FORMAT "\n",
			        gi_base_info_get_name(GI_BASE_INFO(vi)),
			        gi_value_info_get_value(vi));
			g_object_unref(vi);
		}
	}

	n = gi_enum_info_get_n_methods(ei);
	if (n > 0)
	{
		g_print("  Methods (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFunctionInfo *fi = gi_enum_info_get_method(ei, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
			print_callable_signature(GI_CALLABLE_INFO(fi));
			g_print("\n");
			g_object_unref(fi);
		}
	}
}

/*
 * gi_print_interface_info:
 *
 * Pretty-prints a GIInterfaceInfo.
 */
static void
gi_print_interface_info(GIInterfaceInfo *ii)
{
	unsigned int n;
	unsigned int i;

	g_print("  Interface: %s\n", gi_base_info_get_name(GI_BASE_INFO(ii)));

	n = gi_interface_info_get_n_prerequisites(ii);
	if (n > 0)
	{
		g_print("  Prerequisites (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIBaseInfo *req = gi_interface_info_get_prerequisite(ii, i);
			g_print("    %s.%s\n",
			        gi_base_info_get_namespace(req),
			        gi_base_info_get_name(req));
			g_object_unref(req);
		}
	}

	n = gi_interface_info_get_n_methods(ii);
	if (n > 0)
	{
		g_print("  Methods (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFunctionInfo *fi = gi_interface_info_get_method(ii, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
			print_callable_signature(GI_CALLABLE_INFO(fi));
			g_print("\n");
			g_object_unref(fi);
		}
	}

	n = gi_interface_info_get_n_signals(ii);
	if (n > 0)
	{
		g_print("  Signals (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GISignalInfo *si = gi_interface_info_get_signal(ii, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(si)));
			print_callable_signature(GI_CALLABLE_INFO(si));
			g_print("\n");
			g_object_unref(si);
		}
	}

	n = gi_interface_info_get_n_properties(ii);
	if (n > 0)
	{
		g_print("  Properties (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIPropertyInfo *pi = gi_interface_info_get_property(ii, i);
			g_print("    %s\n", gi_base_info_get_name(GI_BASE_INFO(pi)));
			g_object_unref(pi);
		}
	}
}

/*
 * gi_print_constant_info:
 *
 * Pretty-prints a GIConstantInfo.
 */
static void
gi_print_constant_info(GIConstantInfo *ci)
{
	GITypeInfo *ti;
	GITypeTag tag;
	GIArgument value;
	gchar *type_str;

	g_print("  Constant: %s\n", gi_base_info_get_name(GI_BASE_INFO(ci)));

	ti = gi_constant_info_get_type_info(ci);
	type_str = gi_type_info_to_string(ti);
	g_print("  Type: %s\n", type_str);

	tag = gi_type_info_get_tag(ti);
	gi_constant_info_get_value(ci, &value);

	switch (tag)
	{
	case GI_TYPE_TAG_BOOLEAN:
		g_print("  Value: %s\n", value.v_boolean ? "true" : "false");
		break;
	case GI_TYPE_TAG_INT8:
		g_print("  Value: %d\n", (int)value.v_int8);
		break;
	case GI_TYPE_TAG_UINT8:
		g_print("  Value: %u\n", (unsigned)value.v_uint8);
		break;
	case GI_TYPE_TAG_INT16:
		g_print("  Value: %d\n", (int)value.v_int16);
		break;
	case GI_TYPE_TAG_UINT16:
		g_print("  Value: %u\n", (unsigned)value.v_uint16);
		break;
	case GI_TYPE_TAG_INT32:
		g_print("  Value: %" G_GINT32_FORMAT "\n", value.v_int32);
		break;
	case GI_TYPE_TAG_UINT32:
		g_print("  Value: %" G_GUINT32_FORMAT "\n", value.v_uint32);
		break;
	case GI_TYPE_TAG_INT64:
		g_print("  Value: %" G_GINT64_FORMAT "\n", value.v_int64);
		break;
	case GI_TYPE_TAG_UINT64:
		g_print("  Value: %" G_GUINT64_FORMAT "\n", value.v_uint64);
		break;
	case GI_TYPE_TAG_FLOAT:
		g_print("  Value: %g\n", (double)value.v_float);
		break;
	case GI_TYPE_TAG_DOUBLE:
		g_print("  Value: %g\n", value.v_double);
		break;
	case GI_TYPE_TAG_UTF8:
	case GI_TYPE_TAG_FILENAME:
		g_print("  Value: \"%s\"\n",
		        value.v_string ? value.v_string : "(null)");
		break;
	default:
		g_print("  Value: (complex type)\n");
		break;
	}

	gi_constant_info_free_value(ci, &value);
	g_free(type_str);
	g_object_unref(ti);
}

/*
 * gi_print_union_info:
 *
 * Pretty-prints a GIUnionInfo.
 */
static void
gi_print_union_info(GIUnionInfo *ui)
{
	unsigned int n;
	unsigned int i;

	g_print("  Union: %s\n", gi_base_info_get_name(GI_BASE_INFO(ui)));
	g_print("  Size:  %zu bytes\n", gi_union_info_get_size(ui));

	n = gi_union_info_get_n_fields(ui);
	if (n > 0)
	{
		g_print("  Fields (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFieldInfo *fi = gi_union_info_get_field(ui, i);
			g_print("    %s\n", gi_base_info_get_name(GI_BASE_INFO(fi)));
			g_object_unref(fi);
		}
	}

	n = gi_union_info_get_n_methods(ui);
	if (n > 0)
	{
		g_print("  Methods (%u):\n", n);
		for (i = 0; i < n; i++)
		{
			GIFunctionInfo *fi = gi_union_info_get_method(ui, i);
			g_print("    %s", gi_base_info_get_name(GI_BASE_INFO(fi)));
			print_callable_signature(GI_CALLABLE_INFO(fi));
			g_print("\n");
			g_object_unref(fi);
		}
	}
}

/* ── gi list ─────────────────────────────────────────────────────── */

static gboolean
handle_gi_list(BaconGobjectInspectorModule *self, GPtrArray *argv, gint *exit_code)
{
	GIRepository *repo;

	repo = ensure_repo(self);

	if (argv->len < 3)
	{
		/* gi list — show loaded namespaces */
		gchar **ns_list;
		size_t n_ns;
		size_t i;

		ns_list = gi_repository_get_loaded_namespaces(repo, &n_ns);
		if (ns_list == NULL || n_ns == 0)
		{
			g_print("No namespaces loaded. Use 'gi require NAMESPACE' first.\n");
			g_strfreev(ns_list);
			*exit_code = 0;
			return TRUE;
		}

		g_print("Loaded namespaces (%zu):\n", n_ns);
		for (i = 0; i < n_ns; i++)
		{
			const gchar *ver;
			ver = gi_repository_get_version(repo, ns_list[i]);
			g_print("  %-25s  %s\n", ns_list[i], ver ? ver : "");
		}
		g_strfreev(ns_list);
	}
	else
	{
		/* gi list NAMESPACE — list contents of that namespace */
		const gchar *ns;
		unsigned int n_infos;
		unsigned int i;

		ns = g_ptr_array_index(argv, 2);

		/* auto-require if not loaded */
		if (!gi_repository_is_registered(repo, ns, NULL))
		{
			GError *err = NULL;
			gi_repository_require(repo, ns, NULL,
			                      GI_REPOSITORY_LOAD_FLAG_NONE, &err);
			if (err != NULL)
			{
				g_printerr("gi: could not load namespace '%s': %s\n",
				           ns, err->message);
				g_error_free(err);
				*exit_code = 1;
				return TRUE;
			}
		}

		n_infos = gi_repository_get_n_infos(repo, ns);
		g_print("%s (%u entries):\n", ns, n_infos);

		for (i = 0; i < n_infos; i++)
		{
			GIBaseInfo *info;

			info = gi_repository_get_info(repo, ns, i);
			g_print("  %-12s  %s\n",
			        info_kind_name(info),
			        gi_base_info_get_name(info));
			g_object_unref(info);
		}
	}

	*exit_code = 0;
	return TRUE;
}

/* ── gi info ─────────────────────────────────────────────────────── */

static gboolean
handle_gi_info(BaconGobjectInspectorModule *self, GPtrArray *argv, gint *exit_code)
{
	GIRepository *repo;
	const gchar *spec;
	gchar **parts;
	const gchar *ns;
	const gchar *name;
	GIBaseInfo *info;

	repo = ensure_repo(self);

	if (argv->len < 3)
	{
		g_printerr("Usage: gi info NAMESPACE.Name\n");
		*exit_code = 1;
		return TRUE;
	}

	spec = g_ptr_array_index(argv, 2);
	parts = g_strsplit(spec, ".", 2);

	if (parts[0] == NULL || parts[1] == NULL)
	{
		g_printerr("gi info: expected NAMESPACE.Name (e.g. GLib.MainLoop)\n");
		g_strfreev(parts);
		*exit_code = 1;
		return TRUE;
	}

	ns = parts[0];
	name = parts[1];

	/* auto-require if not loaded */
	if (!gi_repository_is_registered(repo, ns, NULL))
	{
		GError *err = NULL;
		gi_repository_require(repo, ns, NULL,
		                      GI_REPOSITORY_LOAD_FLAG_NONE, &err);
		if (err != NULL)
		{
			g_printerr("gi: could not load namespace '%s': %s\n",
			           ns, err->message);
			g_error_free(err);
			g_strfreev(parts);
			*exit_code = 1;
			return TRUE;
		}
	}

	info = gi_repository_find_by_name(repo, ns, name);
	if (info == NULL)
	{
		g_printerr("gi info: '%s' not found in namespace '%s'\n", name, ns);
		g_strfreev(parts);
		*exit_code = 1;
		return TRUE;
	}

	g_print("--- %s.%s [%s] ---\n", ns, name, info_kind_name(info));

	if (gi_base_info_is_deprecated(info))
		g_print("  [DEPRECATED]\n");

	if (GI_IS_FUNCTION_INFO(info))
		gi_print_function_info(GI_FUNCTION_INFO(info));
	else if (GI_IS_OBJECT_INFO(info))
		gi_print_object_info(GI_OBJECT_INFO(info));
	else if (GI_IS_STRUCT_INFO(info))
		gi_print_struct_info(GI_STRUCT_INFO(info));
	else if (GI_IS_ENUM_INFO(info))
		gi_print_enum_info(GI_ENUM_INFO(info));
	else if (GI_IS_INTERFACE_INFO(info))
		gi_print_interface_info(GI_INTERFACE_INFO(info));
	else if (GI_IS_CONSTANT_INFO(info))
		gi_print_constant_info(GI_CONSTANT_INFO(info));
	else if (GI_IS_UNION_INFO(info))
		gi_print_union_info(GI_UNION_INFO(info));
	else if (GI_IS_CALLBACK_INFO(info))
	{
		g_print("  Callback: %s\n", gi_base_info_get_name(info));
		g_print("  Signature: %s", name);
		print_callable_signature(GI_CALLABLE_INFO(info));
		g_print("\n");
	}
	else
	{
		g_print("  (no detailed view for this info type)\n");
	}

	g_print("\n");

	g_object_unref(info);
	g_strfreev(parts);
	*exit_code = 0;
	return TRUE;
}

/* ── gi require ──────────────────────────────────────────────────── */

static gboolean
handle_gi_require(BaconGobjectInspectorModule *self, GPtrArray *argv, gint *exit_code)
{
	GIRepository *repo;
	const gchar *ns;
	const gchar *ver;
	GError *err;

	repo = ensure_repo(self);

	if (argv->len < 3)
	{
		g_printerr("Usage: gi require NAMESPACE [VERSION]\n");
		*exit_code = 1;
		return TRUE;
	}

	ns = g_ptr_array_index(argv, 2);
	ver = (argv->len >= 4) ? g_ptr_array_index(argv, 3) : NULL;

	err = NULL;
	gi_repository_require(repo, ns, ver,
	                      GI_REPOSITORY_LOAD_FLAG_NONE, &err);

	if (err != NULL)
	{
		g_printerr("gi require: %s\n", err->message);
		g_error_free(err);
		*exit_code = 1;
		return TRUE;
	}

	{
		const gchar *loaded_ver;
		loaded_ver = gi_repository_get_version(repo, ns);
		g_print("Loaded %s %s\n", ns, loaded_ver ? loaded_ver : "");
	}

	*exit_code = 0;
	return TRUE;
}

/* ── gi call — argument parsing ──────────────────────────────────── */

/*
 * parse_gi_argument:
 *
 * Converts a string token to a GIArgument based on the expected type tag.
 * Returns TRUE on success.
 */
static gboolean
parse_gi_argument(const gchar *token, GITypeTag tag, GIArgument *arg)
{
	char *end;

	switch (tag)
	{
	case GI_TYPE_TAG_BOOLEAN:
		if (g_ascii_strcasecmp(token, "true") == 0 ||
		    strcmp(token, "1") == 0)
			arg->v_boolean = TRUE;
		else
			arg->v_boolean = FALSE;
		return TRUE;

	case GI_TYPE_TAG_INT8:
		arg->v_int8 = (int8_t)g_ascii_strtoll(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_UINT8:
		arg->v_uint8 = (uint8_t)g_ascii_strtoull(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_INT16:
		arg->v_int16 = (int16_t)g_ascii_strtoll(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_UINT16:
		arg->v_uint16 = (uint16_t)g_ascii_strtoull(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_INT32:
		arg->v_int32 = (int32_t)g_ascii_strtoll(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_UINT32:
		arg->v_uint32 = (uint32_t)g_ascii_strtoull(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_INT64:
		arg->v_int64 = g_ascii_strtoll(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_UINT64:
		arg->v_uint64 = g_ascii_strtoull(token, &end, 0);
		return (*end == '\0');

	case GI_TYPE_TAG_FLOAT:
		arg->v_float = (float)g_ascii_strtod(token, &end);
		return (*end == '\0');

	case GI_TYPE_TAG_DOUBLE:
		arg->v_double = g_ascii_strtod(token, &end);
		return (*end == '\0');

	case GI_TYPE_TAG_UTF8:
	case GI_TYPE_TAG_FILENAME:
		arg->v_string = g_strdup(token);
		return TRUE;

	case GI_TYPE_TAG_GTYPE:
		arg->v_size = g_type_from_name(token);
		return (arg->v_size != G_TYPE_INVALID);

	default:
		return FALSE;
	}
}

/*
 * print_gi_return_value:
 *
 * Prints a GIArgument return value based on the type tag.
 */
static void
print_gi_return_value(GITypeTag tag, GIArgument *retval)
{
	switch (tag)
	{
	case GI_TYPE_TAG_VOID:
		break;
	case GI_TYPE_TAG_BOOLEAN:
		g_print("=> %s\n", retval->v_boolean ? "true" : "false");
		break;
	case GI_TYPE_TAG_INT8:
		g_print("=> %d\n", (int)retval->v_int8);
		break;
	case GI_TYPE_TAG_UINT8:
		g_print("=> %u\n", (unsigned)retval->v_uint8);
		break;
	case GI_TYPE_TAG_INT16:
		g_print("=> %d\n", (int)retval->v_int16);
		break;
	case GI_TYPE_TAG_UINT16:
		g_print("=> %u\n", (unsigned)retval->v_uint16);
		break;
	case GI_TYPE_TAG_INT32:
		g_print("=> %" G_GINT32_FORMAT "\n", retval->v_int32);
		break;
	case GI_TYPE_TAG_UINT32:
		g_print("=> %" G_GUINT32_FORMAT "\n", retval->v_uint32);
		break;
	case GI_TYPE_TAG_INT64:
		g_print("=> %" G_GINT64_FORMAT "\n", retval->v_int64);
		break;
	case GI_TYPE_TAG_UINT64:
		g_print("=> %" G_GUINT64_FORMAT "\n", retval->v_uint64);
		break;
	case GI_TYPE_TAG_FLOAT:
		g_print("=> %g\n", (double)retval->v_float);
		break;
	case GI_TYPE_TAG_DOUBLE:
		g_print("=> %g\n", retval->v_double);
		break;
	case GI_TYPE_TAG_UTF8:
	case GI_TYPE_TAG_FILENAME:
		g_print("=> \"%s\"\n", retval->v_string ? retval->v_string : "(null)");
		break;
	case GI_TYPE_TAG_GTYPE:
		{
			const gchar *tname = g_type_name((GType)retval->v_size);
			g_print("=> GType(%s)\n", tname ? tname : "(unknown)");
		}
		break;
	default:
		if (retval->v_pointer != NULL)
			g_print("=> (pointer %p)\n", retval->v_pointer);
		else
			g_print("=> (null)\n");
		break;
	}
}

/*
 * free_in_args_strings:
 *
 * Frees any g_strdup'd strings in the in_args array for string-type arguments.
 */
static void
free_in_args_strings(GIFunctionInfo *fi, GIArgument *in_args, unsigned int n_in)
{
	unsigned int i;
	unsigned int in_idx;

	in_idx = 0;
	for (i = 0; i < gi_callable_info_get_n_args(GI_CALLABLE_INFO(fi)) && in_idx < n_in; i++)
	{
		GIArgInfo *ai;
		GIDirection dir;

		ai = gi_callable_info_get_arg(GI_CALLABLE_INFO(fi), i);
		dir = gi_arg_info_get_direction(ai);

		if (dir == GI_DIRECTION_IN || dir == GI_DIRECTION_INOUT)
		{
			GITypeInfo *ti;
			GITypeTag tag;

			ti = gi_arg_info_get_type_info(ai);
			tag = gi_type_info_get_tag(ti);

			if ((tag == GI_TYPE_TAG_UTF8 || tag == GI_TYPE_TAG_FILENAME)
			    && in_args[in_idx].v_string != NULL)
			{
				g_free(in_args[in_idx].v_string);
			}

			g_object_unref(ti);
			in_idx++;
		}
		g_object_unref(ai);
	}
}

/* ── gi call ─────────────────────────────────────────────────────── */

/*
 * handle_gi_call:
 *
 * Parses "gi call Namespace.func(arg1, arg2, ...)" and invokes the function.
 *
 * The call syntax accepts arguments as a parenthesised comma-separated
 * list appended to the qualified function name, OR as separate shell words:
 *   gi call GLib.get_user_name()
 *   gi call GLib.ascii_strup("hello", 5)
 *   gi call GLib.ascii_strup "hello" 5
 */
static gboolean
handle_gi_call(BaconGobjectInspectorModule *self, GPtrArray *argv, gint *exit_code)
{
	GIRepository *repo;
	const gchar *raw_spec;
	gchar *spec;
	gchar *paren;
	gchar **parts;
	const gchar *ns;
	const gchar *func_name;
	GIBaseInfo *info;
	GIFunctionInfo *fi;
	unsigned int total_args;
	unsigned int n_in;
	unsigned int n_out;
	unsigned int in_idx;
	unsigned int out_idx;
	unsigned int i;
	GPtrArray *arg_tokens;
	GIArgument *in_args;
	GIArgument *out_args;
	GIArgument retval;
	GITypeInfo *ret_ti;
	GITypeTag ret_tag;
	GError *err;
	gboolean ok;

	repo = ensure_repo(self);

	if (argv->len < 3)
	{
		g_printerr("Usage: gi call NAMESPACE.function(args...)\n");
		*exit_code = 1;
		return TRUE;
	}

	/* build the combined call text from remaining argv words */
	{
		GString *buf;
		guint k;

		buf = g_string_new(NULL);
		for (k = 2; k < argv->len; k++)
		{
			if (k > 2)
				g_string_append_c(buf, ' ');
			g_string_append(buf, g_ptr_array_index(argv, k));
		}
		spec = g_string_free(buf, FALSE);
	}

	/* split off parenthesised argument list, if any */
	arg_tokens = g_ptr_array_new_with_free_func(g_free);

	paren = strchr(spec, '(');
	if (paren != NULL)
	{
		gchar *args_str;
		gchar *close;
		gchar **toks;
		gint t;

		*paren = '\0';
		args_str = paren + 1;

		close = strrchr(args_str, ')');
		if (close != NULL)
			*close = '\0';

		toks = g_strsplit(args_str, ",", -1);
		for (t = 0; toks[t] != NULL; t++)
		{
			gchar *stripped;
			stripped = g_strstrip(g_strdup(toks[t]));
			/* strip surrounding quotes */
			if (stripped[0] != '\0')
			{
				gsize len = strlen(stripped);
				if ((stripped[0] == '"' && stripped[len - 1] == '"') ||
				    (stripped[0] == '\'' && stripped[len - 1] == '\''))
				{
					gchar *unquoted;
					unquoted = g_strndup(stripped + 1, len - 2);
					g_free(stripped);
					stripped = unquoted;
				}
			}
			if (stripped[0] != '\0')
				g_ptr_array_add(arg_tokens, stripped);
			else
				g_free(stripped);
		}
		g_strfreev(toks);
	}
	else
	{
		/* no parens — arguments are separate argv words after the spec */
		/* spec is already just "Namespace.func", extra words already included */
		/* Re-parse: first word is "Namespace.func", remaining are args */
		gchar **words;
		gint w;

		words = g_strsplit(spec, " ", -1);
		g_free(spec);
		spec = g_strdup(words[0]);
		for (w = 1; words[w] != NULL; w++)
		{
			gchar *stripped;
			stripped = g_strstrip(g_strdup(words[w]));
			if (stripped[0] != '\0')
			{
				gsize len = strlen(stripped);
				if ((stripped[0] == '"' && stripped[len - 1] == '"') ||
				    (stripped[0] == '\'' && stripped[len - 1] == '\''))
				{
					gchar *unquoted;
					unquoted = g_strndup(stripped + 1, len - 2);
					g_free(stripped);
					stripped = unquoted;
				}
				g_ptr_array_add(arg_tokens, stripped);
			}
			else
			{
				g_free(stripped);
			}
		}
		g_strfreev(words);
	}

	/* split Namespace.func_name */
	raw_spec = spec;
	parts = g_strsplit(raw_spec, ".", 2);

	if (parts[0] == NULL || parts[1] == NULL)
	{
		g_printerr("gi call: expected NAMESPACE.function (e.g. GLib.get_user_name)\n");
		g_strfreev(parts);
		g_free(spec);
		g_ptr_array_unref(arg_tokens);
		*exit_code = 1;
		return TRUE;
	}

	ns = parts[0];
	func_name = parts[1];

	/* auto-require */
	if (!gi_repository_is_registered(repo, ns, NULL))
	{
		err = NULL;
		gi_repository_require(repo, ns, NULL,
		                      GI_REPOSITORY_LOAD_FLAG_NONE, &err);
		if (err != NULL)
		{
			g_printerr("gi: could not load namespace '%s': %s\n",
			           ns, err->message);
			g_error_free(err);
			g_strfreev(parts);
			g_free(spec);
			g_ptr_array_unref(arg_tokens);
			*exit_code = 1;
			return TRUE;
		}
	}

	info = gi_repository_find_by_name(repo, ns, func_name);
	if (info == NULL)
	{
		g_printerr("gi call: '%s' not found in namespace '%s'\n",
		           func_name, ns);
		g_strfreev(parts);
		g_free(spec);
		g_ptr_array_unref(arg_tokens);
		*exit_code = 1;
		return TRUE;
	}

	if (!GI_IS_FUNCTION_INFO(info))
	{
		g_printerr("gi call: '%s.%s' is a %s, not a function\n",
		           ns, func_name, info_kind_name(info));
		g_object_unref(info);
		g_strfreev(parts);
		g_free(spec);
		g_ptr_array_unref(arg_tokens);
		*exit_code = 1;
		return TRUE;
	}

	fi = GI_FUNCTION_INFO(info);

	/* count in and out arguments */
	total_args = gi_callable_info_get_n_args(GI_CALLABLE_INFO(fi));
	n_in = 0;
	n_out = 0;

	for (i = 0; i < total_args; i++)
	{
		GIArgInfo *ai;
		GIDirection dir;

		ai = gi_callable_info_get_arg(GI_CALLABLE_INFO(fi), i);
		dir = gi_arg_info_get_direction(ai);

		if (dir == GI_DIRECTION_IN || dir == GI_DIRECTION_INOUT)
			n_in++;
		if (dir == GI_DIRECTION_OUT || dir == GI_DIRECTION_INOUT)
			n_out++;

		g_object_unref(ai);
	}

	if (arg_tokens->len != n_in)
	{
		g_printerr("gi call: %s.%s expects %u argument(s), got %u\n",
		           ns, func_name, n_in, arg_tokens->len);
		g_object_unref(info);
		g_strfreev(parts);
		g_free(spec);
		g_ptr_array_unref(arg_tokens);
		*exit_code = 1;
		return TRUE;
	}

	/* build argument arrays */
	in_args = g_new0(GIArgument, n_in > 0 ? n_in : 1);
	out_args = g_new0(GIArgument, n_out > 0 ? n_out : 1);
	memset(&retval, 0, sizeof(retval));

	in_idx = 0;
	out_idx = 0;

	for (i = 0; i < total_args; i++)
	{
		GIArgInfo *ai;
		GIDirection dir;

		ai = gi_callable_info_get_arg(GI_CALLABLE_INFO(fi), i);
		dir = gi_arg_info_get_direction(ai);

		if (dir == GI_DIRECTION_IN || dir == GI_DIRECTION_INOUT)
		{
			GITypeInfo *ti;
			GITypeTag tag;
			const gchar *tok;

			ti = gi_arg_info_get_type_info(ai);
			tag = gi_type_info_get_tag(ti);
			tok = g_ptr_array_index(arg_tokens, in_idx);

			if (!parse_gi_argument(tok, tag, &in_args[in_idx]))
			{
				g_printerr("gi call: cannot parse argument %u ('%s') as %s\n",
				           in_idx, tok, gi_type_tag_to_string(tag));
				free_in_args_strings(fi, in_args, in_idx);
				g_free(in_args);
				g_free(out_args);
				g_object_unref(ti);
				g_object_unref(ai);
				g_object_unref(info);
				g_strfreev(parts);
				g_free(spec);
				g_ptr_array_unref(arg_tokens);
				*exit_code = 1;
				return TRUE;
			}

			g_object_unref(ti);
			in_idx++;
		}

		if (dir == GI_DIRECTION_OUT || dir == GI_DIRECTION_INOUT)
			out_idx++;

		g_object_unref(ai);
	}

	/* invoke */
	err = NULL;
	ok = gi_function_info_invoke(fi, in_args, n_in, out_args, n_out,
	                             &retval, &err);

	if (!ok)
	{
		g_printerr("gi call: invocation failed: %s\n",
		           err ? err->message : "unknown error");
		if (err != NULL)
			g_error_free(err);
		free_in_args_strings(fi, in_args, n_in);
		g_free(in_args);
		g_free(out_args);
		g_object_unref(info);
		g_strfreev(parts);
		g_free(spec);
		g_ptr_array_unref(arg_tokens);
		*exit_code = 1;
		return TRUE;
	}

	/* print return value */
	ret_ti = gi_callable_info_get_return_type(GI_CALLABLE_INFO(fi));
	ret_tag = gi_type_info_get_tag(ret_ti);
	print_gi_return_value(ret_tag, &retval);

	/* print out arguments */
	out_idx = 0;
	for (i = 0; i < total_args; i++)
	{
		GIArgInfo *ai;
		GIDirection dir;

		ai = gi_callable_info_get_arg(GI_CALLABLE_INFO(fi), i);
		dir = gi_arg_info_get_direction(ai);

		if (dir == GI_DIRECTION_OUT || dir == GI_DIRECTION_INOUT)
		{
			GITypeInfo *ti;
			GITypeTag tag;

			ti = gi_arg_info_get_type_info(ai);
			tag = gi_type_info_get_tag(ti);

			g_print("[out] %s ", gi_base_info_get_name(GI_BASE_INFO(ai)));
			print_gi_return_value(tag, &out_args[out_idx]);

			g_object_unref(ti);
			out_idx++;
		}

		g_object_unref(ai);
	}

	/* free return string if applicable */
	if ((ret_tag == GI_TYPE_TAG_UTF8 || ret_tag == GI_TYPE_TAG_FILENAME)
	    && gi_callable_info_get_caller_owns(GI_CALLABLE_INFO(fi)) != GI_TRANSFER_NOTHING
	    && retval.v_string != NULL)
	{
		g_free(retval.v_string);
	}

	g_object_unref(ret_ti);
	free_in_args_strings(fi, in_args, n_in);
	g_free(in_args);
	g_free(out_args);
	g_object_unref(info);
	g_strfreev(parts);
	g_free(spec);
	g_ptr_array_unref(arg_tokens);

	*exit_code = 0;
	return TRUE;
}

/* ── gi help ─────────────────────────────────────────────────────── */

static void
print_gi_help(void)
{
	g_print("gi - GObject Introspection shell interface\n"
	        "\n"
	        "Usage:\n"
	        "  gi list                      List loaded namespaces\n"
	        "  gi list NAMESPACE            List types/functions in a namespace\n"
	        "  gi info NAMESPACE.Name       Detailed info about a type or function\n"
	        "  gi require NAMESPACE [VER]   Load a typelib\n"
	        "  gi call NS.func(args...)     Call a GI-annotated function\n"
	        "  gi --help                    Show this help\n"
	        "\n"
	        "Examples:\n"
	        "  gi require GLib\n"
	        "  gi list GLib\n"
	        "  gi info GLib.MainLoop\n"
	        "  gi call GLib.get_user_name()\n"
	        "  gi call GLib.ascii_strup(\"hello\", 5)\n"
	        "\n"
	        "Namespaces are auto-loaded on first access by list/info/call.\n"
	        "Argument types supported: boolean, integers, floats, strings,\n"
	        "GType names. Complex types (arrays, structs) are not yet supported.\n");
}

/* ═══════════════════════════════════════════════════════════════════
 *  BaconModule virtual methods
 * ═══════════════════════════════════════════════════════════════════ */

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
	return "GObject type introspection (inspect TYPE_NAME, gi ...)";
}

/* ═══════════════════════════════════════════════════════════════════
 *  BaconCommandInterceptor
 * ═══════════════════════════════════════════════════════════════════ */

static gboolean
handle_inspect_command(GPtrArray *argv, gint *exit_code)
{
	const gchar *type_name;
	GType type;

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

static gboolean
handle_gi_command(BaconGobjectInspectorModule *self, GPtrArray *argv, gint *exit_code)
{
	const gchar *subcmd;

	/* check for --help / -h anywhere */
	{
		guint i;
		for (i = 1; i < argv->len; i++)
		{
			const gchar *arg = g_ptr_array_index(argv, i);
			if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0)
			{
				print_gi_help();
				*exit_code = 0;
				return TRUE;
			}
		}
	}

	if (argv->len < 2)
	{
		print_gi_help();
		*exit_code = 0;
		return TRUE;
	}

	subcmd = g_ptr_array_index(argv, 1);

	if (strcmp(subcmd, "list") == 0)
		return handle_gi_list(self, argv, exit_code);
	if (strcmp(subcmd, "info") == 0)
		return handle_gi_info(self, argv, exit_code);
	if (strcmp(subcmd, "require") == 0)
		return handle_gi_require(self, argv, exit_code);
	if (strcmp(subcmd, "call") == 0)
		return handle_gi_call(self, argv, exit_code);

	g_printerr("gi: unknown subcommand '%s'\n", subcmd);
	g_printerr("Run 'gi --help' for usage.\n");
	*exit_code = 1;
	return TRUE;
}

static gboolean
bacon_gobject_inspector_module_intercept_command(BaconCommandInterceptor *interceptor,
                                                  gpointer                pipeline,
                                                  gint                   *exit_code)
{
	BaconGobjectInspectorModule *self;
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;

	self = BACON_GOBJECT_INSPECTOR_MODULE(interceptor);

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);

	if (strcmp(cmd, "inspect") == 0)
		return handle_inspect_command(argv, exit_code);

	if (strcmp(cmd, "gi") == 0)
		return handle_gi_command(self, argv, exit_code);

	return FALSE;
}

static void
bacon_gobject_inspector_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_gobject_inspector_module_intercept_command;
}

/* ═══════════════════════════════════════════════════════════════════
 *  BaconCompletionProvider
 * ═══════════════════════════════════════════════════════════════════ */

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

static const gchar *gi_subcommands[] = {
	"list",
	"info",
	"require",
	"call",
	"--help",
	NULL
};

/*
 * get_loaded_ns_completions:
 *
 * Returns namespace names (optionally prefixed) from the repo.
 */
static GPtrArray *
get_loaded_ns_completions(BaconGobjectInspectorModule *self, const gchar *prefix)
{
	GPtrArray *results;
	GIRepository *repo;
	gchar **ns_list;
	size_t n_ns;
	size_t i;
	gsize prefix_len;

	results = g_ptr_array_new_with_free_func(g_free);
	repo = ensure_repo(self);

	ns_list = gi_repository_get_loaded_namespaces(repo, &n_ns);
	if (ns_list == NULL)
		return results;

	prefix_len = prefix ? strlen(prefix) : 0;

	for (i = 0; i < n_ns; i++)
	{
		if (prefix_len == 0 || g_str_has_prefix(ns_list[i], prefix))
			g_ptr_array_add(results, g_strdup(ns_list[i]));
	}

	g_strfreev(ns_list);
	return results;
}

static GPtrArray *
bacon_gobject_inspector_module_complete(BaconCompletionProvider *provider,
                                         const gchar            *line,
                                         guint                   cursor_pos)
{
	BaconGobjectInspectorModule *self;
	GPtrArray   *results;
	const gchar *prefix;
	gsize        prefix_len;
	gsize        i;

	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	self = BACON_GOBJECT_INSPECTOR_MODULE(provider);

	/* complete the command name itself: "inspec" -> "inspect", "g" -> "gi" */
	if (g_str_has_prefix("inspect", line) && strlen(line) <= 7)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("inspect"));
		/* also offer "gi" if it matches */
		if (g_str_has_prefix("gi", line))
			g_ptr_array_add(results, g_strdup("gi"));
		return results;
	}

	if (g_str_has_prefix("gi", line) && strlen(line) <= 2)
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("gi"));
		return results;
	}

	/* complete type names after "inspect " */
	if (g_str_has_prefix(line, "inspect "))
	{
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

	/* complete "gi " subcommands */
	if (g_str_has_prefix(line, "gi "))
	{
		const gchar *after_gi;
		gchar **words;
		gint n_words;

		after_gi = line + 3;

		/* count words after "gi " */
		words = g_strsplit(after_gi, " ", -1);
		n_words = 0;
		for (i = 0; words[i] != NULL; i++)
			n_words++;

		/* completing the subcommand itself */
		if (n_words <= 1)
		{
			prefix = after_gi;
			prefix_len = strlen(prefix);

			results = g_ptr_array_new_with_free_func(g_free);
			for (i = 0; gi_subcommands[i] != NULL; i++)
			{
				if (prefix_len == 0 ||
				    g_str_has_prefix(gi_subcommands[i], prefix))
				{
					g_ptr_array_add(results, g_strdup(gi_subcommands[i]));
				}
			}

			g_strfreev(words);

			if (results->len == 0)
			{
				g_ptr_array_unref(results);
				return NULL;
			}

			return results;
		}

		/* completing namespace after subcommand: "gi list G" -> "GLib", etc. */
		if (n_words == 2 &&
		    (strcmp(words[0], "list") == 0 ||
		     strcmp(words[0], "info") == 0 ||
		     strcmp(words[0], "require") == 0 ||
		     strcmp(words[0], "call") == 0))
		{
			results = get_loaded_ns_completions(self, words[1]);
			g_strfreev(words);

			if (results->len == 0)
			{
				g_ptr_array_unref(results);
				return NULL;
			}

			return results;
		}

		g_strfreev(words);
	}

	return NULL;
}

static void
bacon_gobject_inspector_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_gobject_inspector_module_complete;
}

/* ═══════════════════════════════════════════════════════════════════
 *  GObject lifecycle
 * ═══════════════════════════════════════════════════════════════════ */

static void
bacon_gobject_inspector_module_finalize(GObject *object)
{
	BaconGobjectInspectorModule *self;

	self = BACON_GOBJECT_INSPECTOR_MODULE(object);

	g_clear_object(&self->gi_repo);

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
	self->gi_repo = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_GOBJECT_INSPECTOR_MODULE;
}

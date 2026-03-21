/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-dbus-module.c - D-Bus shell integration
 *
 * This module extends BaconModule and implements:
 *   - BaconStartupShutdown:      registers/unregisters D-Bus name
 *   - BaconCommandInterceptor:   provides the `dbus` builtin command
 *   - BaconCompletionProvider:   tab-completion for `dbus` subcommands
 *
 * On startup, registers the session bus name "com.bacon.Shell" and
 * exposes the following methods on /com/bacon/Shell:
 *   - GetCwd()           -> s (string)
 *   - GetHistory(n)      -> as (array of strings)
 *   - ListJobs()         -> a(usb) (array of (id, command, running))
 *   - Execute(command)   -> i (exit code)
 *
 * The `dbus` builtin provides:
 *   - dbus call [--system] DEST OBJECT INTERFACE.METHOD [args...]
 *   - dbus get [--system] DEST OBJECT INTERFACE.PROPERTY
 *   - dbus set [--system] DEST OBJECT INTERFACE.PROPERTY VALUE
 *   - dbus introspect [--system] DEST OBJECT
 *   - dbus list-names [--system]
 *   - dbus monitor [--system] DEST OBJECT INTERFACE.SIGNAL
 *   - dbus --help / dbus -h
 */

#define BACON_COMPILATION
#include "bacon-dbus-module.h"
#include <interfaces/bacon-startup-shutdown.h>
#include <interfaces/bacon-command-interceptor.h>
#include <interfaces/bacon-completion-provider.h>
#include <core/bacon-shell.h>
#include <core/bacon-history.h>
#include <core/bacon-job-manager.h>
#include <core/bacon-pipeline.h>
#include <core/bacon-pipeline-stage.h>
#include <bacon-types.h>

#include <gio/gio.h>
#include <gmodule.h>
#include <string.h>
#include <stdio.h>
#include <signal.h>

/* ── D-Bus introspection XML ───────────────────────────────────────── */

static const gchar introspection_xml[] =
	"<node>"
	"  <interface name='com.bacon.Shell'>"
	"    <method name='GetCwd'>"
	"      <arg type='s' name='cwd' direction='out'/>"
	"    </method>"
	"    <method name='GetHistory'>"
	"      <arg type='u' name='count' direction='in'/>"
	"      <arg type='as' name='entries' direction='out'/>"
	"    </method>"
	"    <method name='ListJobs'>"
	"      <arg type='a(usb)' name='jobs' direction='out'/>"
	"    </method>"
	"    <method name='Execute'>"
	"      <arg type='s' name='command' direction='in'/>"
	"      <arg type='i' name='exit_code' direction='out'/>"
	"    </method>"
	"  </interface>"
	"</node>";

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconDbusModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;           /* weak ref */
	guint        bus_owner_id;
	guint        registration_id;
	GDBusConnection *connection;
	GDBusNodeInfo   *introspection_data;
	guint        monitor_sub_id;  /* signal subscription for monitor */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_dbus_module_startup_shutdown_init(BaconStartupShutdownInterface *iface);
static void bacon_dbus_module_command_interceptor_init(BaconCommandInterceptorInterface *iface);
static void bacon_dbus_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconDbusModule, bacon_dbus_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_dbus_module_startup_shutdown_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
	                      bacon_dbus_module_command_interceptor_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_dbus_module_completion_provider_init))

/* ── D-Bus method handler (com.bacon.Shell) ───────────────────────── */

static void
handle_method_call(GDBusConnection       *connection,
                   const gchar           *sender,
                   const gchar           *object_path,
                   const gchar           *interface_name,
                   const gchar           *method_name,
                   GVariant              *parameters,
                   GDBusMethodInvocation *invocation,
                   gpointer               user_data)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(user_data);

	(void)connection;
	(void)sender;
	(void)object_path;
	(void)interface_name;

	if (strcmp(method_name, "GetCwd") == 0)
	{
		gchar *cwd = g_get_current_dir();
		g_dbus_method_invocation_return_value(invocation,
			g_variant_new("(s)", cwd));
		g_free(cwd);
	}
	else if (strcmp(method_name, "GetHistory") == 0)
	{
		guint32 count;
		BaconHistory *history;
		GVariantBuilder builder;
		guint len;
		guint i;
		guint start;

		g_variant_get(parameters, "(u)", &count);

		g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));

		if (self->shell != NULL)
		{
			history = bacon_shell_get_history(self->shell);
			if (history != NULL)
			{
				len = bacon_history_get_length(history);
				start = (count > 0 && count < len) ? len - count : 0;
				for (i = start; i < len; i++)
				{
					const gchar *entry = bacon_history_get(history, i);
					if (entry != NULL)
						g_variant_builder_add(&builder, "s", entry);
				}
			}
		}

		g_dbus_method_invocation_return_value(invocation,
			g_variant_new("(as)", &builder));
	}
	else if (strcmp(method_name, "ListJobs") == 0)
	{
		GVariantBuilder builder;
		GList *jobs;
		GList *l;

		g_variant_builder_init(&builder, G_VARIANT_TYPE("a(usb)"));

		if (self->shell != NULL)
		{
			BaconJobManager *jm = bacon_shell_get_job_manager(self->shell);
			if (jm != NULL)
			{
				jobs = bacon_job_manager_list_jobs(jm);
				for (l = jobs; l != NULL; l = l->next)
				{
					BaconJob *job = l->data;
					g_variant_builder_add(&builder, "(usb)",
					                      job->id,
					                      job->command ? job->command : "",
					                      job->running);
					bacon_job_free(job);
				}
				g_list_free(jobs);
			}
		}

		g_dbus_method_invocation_return_value(invocation,
			g_variant_new("(a(usb))", &builder));
	}
	else if (strcmp(method_name, "Execute") == 0)
	{
		const gchar *command;
		gint exit_code = 1;

		g_variant_get(parameters, "(&s)", &command);

		if (self->shell != NULL)
			exit_code = bacon_shell_execute_line(self->shell, command);

		g_dbus_method_invocation_return_value(invocation,
			g_variant_new("(i)", exit_code));
	}
	else
	{
		g_dbus_method_invocation_return_error(invocation,
			G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
			"Unknown method: %s", method_name);
	}
}

static const GDBusInterfaceVTable interface_vtable =
{
	handle_method_call,
	NULL,  /* get_property */
	NULL,  /* set_property */
	{ NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL }
};

/* ── bus name callbacks ────────────────────────────────────────────── */

static void
on_bus_acquired(GDBusConnection *connection,
                const gchar     *name,
                gpointer         user_data)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(user_data);
	GError *error = NULL;

	(void)name;

	self->connection = connection;

	self->registration_id = g_dbus_connection_register_object(
		connection,
		"/com/bacon/Shell",
		self->introspection_data->interfaces[0],
		&interface_vtable,
		self,
		NULL,
		&error);

	if (self->registration_id == 0)
	{
		g_warning("dbus module: failed to register object: %s",
		          error ? error->message : "unknown error");
		g_clear_error(&error);
	}
}

static void
on_name_acquired(GDBusConnection *connection,
                 const gchar     *name,
                 gpointer         user_data)
{
	(void)connection;
	(void)name;
	(void)user_data;
}

static void
on_name_lost(GDBusConnection *connection,
             const gchar     *name,
             gpointer         user_data)
{
	(void)connection;
	(void)name;
	(void)user_data;

	g_warning("dbus module: lost bus name 'com.bacon.Shell'");
}

/* ── dbus builtin helpers ──────────────────────────────────────────── */

/*
 * split_interface_member:
 * @dotted: a string like "org.freedesktop.DBus.Peer.Ping"
 * @iface_out: (out): the interface portion ("org.freedesktop.DBus.Peer")
 * @member_out: (out): the member portion ("Ping")
 *
 * Splits the last dot-separated component as the member name.
 * Returns %TRUE on success, %FALSE if no dot found.
 * Caller must free @iface_out.
 */
static gboolean
split_interface_member(const gchar  *dotted,
                       gchar       **iface_out,
                       const gchar **member_out)
{
	const gchar *last_dot;

	last_dot = strrchr(dotted, '.');
	if (last_dot == NULL || last_dot == dotted || *(last_dot + 1) == '\0')
		return FALSE;

	*iface_out = g_strndup(dotted, (gsize)(last_dot - dotted));
	*member_out = last_dot + 1;
	return TRUE;
}

/*
 * get_bus_connection:
 * @use_system: if %TRUE, connect to system bus; otherwise session bus
 * @error: return location for error
 *
 * Returns a synchronous connection to the requested bus.
 * Caller must g_object_unref() the returned connection.
 */
static GDBusConnection *
get_bus_connection(gboolean   use_system,
                   GError   **error)
{
	GBusType bus_type;

	bus_type = use_system ? G_BUS_TYPE_SYSTEM : G_BUS_TYPE_SESSION;
	return g_bus_get_sync(bus_type, NULL, error);
}

static void
print_help(void)
{
	g_print("dbus - D-Bus client\n"
	        "\n"
	        "Usage:\n"
	        "  dbus call [--system] DEST OBJECT INTERFACE.METHOD [ARGS...]\n"
	        "  dbus get [--system] DEST OBJECT INTERFACE.PROPERTY\n"
	        "  dbus set [--system] DEST OBJECT INTERFACE.PROPERTY VALUE\n"
	        "  dbus introspect [--system] DEST OBJECT\n"
	        "  dbus list-names [--system]\n"
	        "  dbus monitor [--system] DEST OBJECT INTERFACE.SIGNAL\n"
	        "  dbus --help\n"
	        "\n"
	        "Options:\n"
	        "  --system    Use the system bus (default: session bus)\n"
	        "\n"
	        "ARGS for 'call' are GVariant text format strings, e.g.:\n"
	        "  dbus call org.freedesktop.DBus /org/freedesktop/DBus \\\n"
	        "    org.freedesktop.DBus.GetNameOwner \"('com.bacon.Shell',)\"\n"
	        "\n"
	        "Examples:\n"
	        "  dbus list-names\n"
	        "  dbus introspect org.freedesktop.DBus /org/freedesktop/DBus\n"
	        "  dbus call org.freedesktop.DBus /org/freedesktop/DBus \\\n"
	        "    org.freedesktop.DBus.ListNames\n"
	        "  dbus get org.freedesktop.Notifications \\\n"
	        "    /org/freedesktop/Notifications \\\n"
	        "    org.freedesktop.DBus.Properties.Name\n"
	        "  dbus monitor org.freedesktop.DBus /org/freedesktop/DBus \\\n"
	        "    org.freedesktop.DBus.NameOwnerChanged\n");
}

/*
 * cmd_dbus_call:
 *
 * dbus call [--system] DEST OBJECT INTERFACE.METHOD [args...]
 */
static gint
cmd_dbus_call(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	const gchar *dest;
	const gchar *object;
	const gchar *dotted;
	gchar *iface_name = NULL;
	const gchar *method_name;
	GDBusConnection *conn = NULL;
	GVariant *params = NULL;
	GVariant *result = NULL;
	GError *error = NULL;
	gint ret = 0;

	idx = start;

	/* check for --system flag */
	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	/* need at least DEST OBJECT INTERFACE.METHOD */
	if (idx + 3 > argv->len)
	{
		g_printerr("dbus call: expected DEST OBJECT INTERFACE.METHOD [ARGS...]\n");
		return 1;
	}

	dest   = g_ptr_array_index(argv, idx);
	object = g_ptr_array_index(argv, idx + 1);
	dotted = g_ptr_array_index(argv, idx + 2);
	idx += 3;

	if (!split_interface_member(dotted, &iface_name, &method_name))
	{
		g_printerr("dbus call: invalid INTERFACE.METHOD: %s\n", dotted);
		return 1;
	}

	/* parse optional args as a GVariant tuple */
	if (idx < argv->len)
	{
		GString *args_str;
		guint i;

		args_str = g_string_new(NULL);
		for (i = idx; i < argv->len; i++)
		{
			const gchar *a = g_ptr_array_index(argv, i);
			if (a != NULL)
			{
				if (args_str->len > 0)
					g_string_append_c(args_str, ' ');
				g_string_append(args_str, a);
			}
		}

		params = g_variant_parse(NULL, args_str->str, NULL, NULL, &error);
		g_string_free(args_str, TRUE);

		if (params == NULL)
		{
			g_printerr("dbus call: failed to parse arguments: %s\n",
			           error->message);
			g_error_free(error);
			g_free(iface_name);
			return 1;
		}

		/* wrap in tuple if not already one */
		if (!g_variant_is_of_type(params, G_VARIANT_TYPE_TUPLE))
		{
			GVariant *wrapped;
			wrapped = g_variant_new_tuple(&params, 1);
			params = wrapped;
		}
	}

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus call: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		g_free(iface_name);
		if (params != NULL)
			g_variant_unref(params);
		return 1;
	}

	result = g_dbus_connection_call_sync(conn,
	                                     dest,
	                                     object,
	                                     iface_name,
	                                     method_name,
	                                     params,
	                                     NULL,
	                                     G_DBUS_CALL_FLAGS_NONE,
	                                     -1,
	                                     NULL,
	                                     &error);

	if (result == NULL)
	{
		g_printerr("dbus call: %s\n", error->message);
		g_error_free(error);
		ret = 1;
	}
	else
	{
		gchar *printed;
		printed = g_variant_print(result, TRUE);
		g_print("%s\n", printed);
		g_free(printed);
		g_variant_unref(result);
	}

	g_object_unref(conn);
	g_free(iface_name);
	return ret;
}

/*
 * cmd_dbus_get:
 *
 * dbus get [--system] DEST OBJECT INTERFACE.PROPERTY
 */
static gint
cmd_dbus_get(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	const gchar *dest;
	const gchar *object;
	const gchar *dotted;
	gchar *iface_name = NULL;
	const gchar *prop_name;
	GDBusConnection *conn = NULL;
	GVariant *result = NULL;
	GError *error = NULL;
	gint ret = 0;

	idx = start;

	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	if (idx + 3 > argv->len)
	{
		g_printerr("dbus get: expected DEST OBJECT INTERFACE.PROPERTY\n");
		return 1;
	}

	dest   = g_ptr_array_index(argv, idx);
	object = g_ptr_array_index(argv, idx + 1);
	dotted = g_ptr_array_index(argv, idx + 2);

	if (!split_interface_member(dotted, &iface_name, &prop_name))
	{
		g_printerr("dbus get: invalid INTERFACE.PROPERTY: %s\n", dotted);
		return 1;
	}

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus get: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		g_free(iface_name);
		return 1;
	}

	result = g_dbus_connection_call_sync(conn,
	                                     dest,
	                                     object,
	                                     "org.freedesktop.DBus.Properties",
	                                     "Get",
	                                     g_variant_new("(ss)", iface_name, prop_name),
	                                     G_VARIANT_TYPE("(v)"),
	                                     G_DBUS_CALL_FLAGS_NONE,
	                                     -1,
	                                     NULL,
	                                     &error);

	if (result == NULL)
	{
		g_printerr("dbus get: %s\n", error->message);
		g_error_free(error);
		ret = 1;
	}
	else
	{
		GVariant *value;
		gchar *printed;

		g_variant_get(result, "(v)", &value);
		printed = g_variant_print(value, TRUE);
		g_print("%s\n", printed);
		g_free(printed);
		g_variant_unref(value);
		g_variant_unref(result);
	}

	g_object_unref(conn);
	g_free(iface_name);
	return ret;
}

/*
 * cmd_dbus_set:
 *
 * dbus set [--system] DEST OBJECT INTERFACE.PROPERTY VALUE
 */
static gint
cmd_dbus_set(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	const gchar *dest;
	const gchar *object;
	const gchar *dotted;
	const gchar *value_str;
	gchar *iface_name = NULL;
	const gchar *prop_name;
	GDBusConnection *conn = NULL;
	GVariant *value = NULL;
	GVariant *result = NULL;
	GError *error = NULL;
	gint ret = 0;

	idx = start;

	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	if (idx + 4 > argv->len)
	{
		g_printerr("dbus set: expected DEST OBJECT INTERFACE.PROPERTY VALUE\n");
		return 1;
	}

	dest      = g_ptr_array_index(argv, idx);
	object    = g_ptr_array_index(argv, idx + 1);
	dotted    = g_ptr_array_index(argv, idx + 2);
	value_str = g_ptr_array_index(argv, idx + 3);

	if (!split_interface_member(dotted, &iface_name, &prop_name))
	{
		g_printerr("dbus set: invalid INTERFACE.PROPERTY: %s\n", dotted);
		return 1;
	}

	value = g_variant_parse(NULL, value_str, NULL, NULL, &error);
	if (value == NULL)
	{
		g_printerr("dbus set: failed to parse value: %s\n", error->message);
		g_error_free(error);
		g_free(iface_name);
		return 1;
	}

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus set: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		g_free(iface_name);
		g_variant_unref(value);
		return 1;
	}

	result = g_dbus_connection_call_sync(conn,
	                                     dest,
	                                     object,
	                                     "org.freedesktop.DBus.Properties",
	                                     "Set",
	                                     g_variant_new("(ssv)", iface_name, prop_name, value),
	                                     NULL,
	                                     G_DBUS_CALL_FLAGS_NONE,
	                                     -1,
	                                     NULL,
	                                     &error);

	if (result == NULL)
	{
		g_printerr("dbus set: %s\n", error->message);
		g_error_free(error);
		ret = 1;
	}
	else
	{
		g_variant_unref(result);
	}

	g_object_unref(conn);
	g_free(iface_name);
	return ret;
}

/*
 * cmd_dbus_introspect:
 *
 * dbus introspect [--system] DEST OBJECT
 */
static gint
cmd_dbus_introspect(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	const gchar *dest;
	const gchar *object;
	GDBusConnection *conn = NULL;
	GVariant *result = NULL;
	GError *error = NULL;
	gint ret = 0;

	idx = start;

	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	if (idx + 2 > argv->len)
	{
		g_printerr("dbus introspect: expected DEST OBJECT\n");
		return 1;
	}

	dest   = g_ptr_array_index(argv, idx);
	object = g_ptr_array_index(argv, idx + 1);

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus introspect: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		return 1;
	}

	result = g_dbus_connection_call_sync(conn,
	                                     dest,
	                                     object,
	                                     "org.freedesktop.DBus.Introspectable",
	                                     "Introspect",
	                                     NULL,
	                                     G_VARIANT_TYPE("(s)"),
	                                     G_DBUS_CALL_FLAGS_NONE,
	                                     -1,
	                                     NULL,
	                                     &error);

	if (result == NULL)
	{
		g_printerr("dbus introspect: %s\n", error->message);
		g_error_free(error);
		ret = 1;
	}
	else
	{
		const gchar *xml;

		g_variant_get(result, "(&s)", &xml);
		g_print("%s\n", xml);
		g_variant_unref(result);
	}

	g_object_unref(conn);
	return ret;
}

/*
 * cmd_dbus_list_names:
 *
 * dbus list-names [--system]
 */
static gint
cmd_dbus_list_names(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	GDBusConnection *conn = NULL;
	GVariant *result = NULL;
	GError *error = NULL;
	gint ret = 0;

	idx = start;

	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus list-names: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		return 1;
	}

	result = g_dbus_connection_call_sync(conn,
	                                     "org.freedesktop.DBus",
	                                     "/org/freedesktop/DBus",
	                                     "org.freedesktop.DBus",
	                                     "ListNames",
	                                     NULL,
	                                     G_VARIANT_TYPE("(as)"),
	                                     G_DBUS_CALL_FLAGS_NONE,
	                                     -1,
	                                     NULL,
	                                     &error);

	if (result == NULL)
	{
		g_printerr("dbus list-names: %s\n", error->message);
		g_error_free(error);
		ret = 1;
	}
	else
	{
		GVariantIter *iter;
		const gchar *name;

		g_variant_get(result, "(as)", &iter);
		while (g_variant_iter_loop(iter, "&s", &name))
			g_print("%s\n", name);
		g_variant_iter_free(iter);
		g_variant_unref(result);
	}

	g_object_unref(conn);
	return ret;
}

/*
 * on_signal_received:
 *
 * Callback for dbus monitor — prints each received signal to stdout.
 */
static void
on_signal_received(GDBusConnection *connection,
                   const gchar     *sender_name,
                   const gchar     *object_path,
                   const gchar     *interface_name,
                   const gchar     *signal_name,
                   GVariant        *parameters,
                   gpointer         user_data)
{
	gchar *params_str;

	(void)connection;
	(void)user_data;

	params_str = g_variant_print(parameters, TRUE);
	g_print("%s %s %s.%s %s\n",
	        sender_name ? sender_name : "(unknown)",
	        object_path ? object_path : "/",
	        interface_name ? interface_name : "",
	        signal_name ? signal_name : "",
	        params_str);
	g_free(params_str);
}

/* flag to break out of the monitor main loop on SIGINT */
static volatile sig_atomic_t monitor_interrupted = 0;

static void
monitor_sigint_handler(int signo)
{
	(void)signo;
	monitor_interrupted = 1;
}

/*
 * cmd_dbus_monitor:
 *
 * dbus monitor [--system] DEST OBJECT INTERFACE.SIGNAL
 *
 * Subscribes to a specific signal and prints received signals to
 * stdout.  Runs until interrupted (Ctrl-C).
 */
static gint
cmd_dbus_monitor(GPtrArray *argv, guint start)
{
	gboolean use_system = FALSE;
	guint idx;
	const gchar *dest;
	const gchar *object;
	const gchar *dotted;
	gchar *iface_name = NULL;
	const gchar *signal_name;
	GDBusConnection *conn = NULL;
	GError *error = NULL;
	guint sub_id;
	GMainContext *ctx;
	struct sigaction sa;
	struct sigaction old_sa;

	idx = start;

	if (idx < argv->len)
	{
		const gchar *arg = g_ptr_array_index(argv, idx);
		if (arg != NULL && strcmp(arg, "--system") == 0)
		{
			use_system = TRUE;
			idx++;
		}
	}

	if (idx + 3 > argv->len)
	{
		g_printerr("dbus monitor: expected DEST OBJECT INTERFACE.SIGNAL\n");
		return 1;
	}

	dest   = g_ptr_array_index(argv, idx);
	object = g_ptr_array_index(argv, idx + 1);
	dotted = g_ptr_array_index(argv, idx + 2);

	if (!split_interface_member(dotted, &iface_name, &signal_name))
	{
		g_printerr("dbus monitor: invalid INTERFACE.SIGNAL: %s\n", dotted);
		return 1;
	}

	conn = get_bus_connection(use_system, &error);
	if (conn == NULL)
	{
		g_printerr("dbus monitor: failed to connect to %s bus: %s\n",
		           use_system ? "system" : "session", error->message);
		g_error_free(error);
		g_free(iface_name);
		return 1;
	}

	sub_id = g_dbus_connection_signal_subscribe(conn,
	                                            dest,
	                                            iface_name,
	                                            signal_name,
	                                            object,
	                                            NULL,
	                                            G_DBUS_SIGNAL_FLAGS_NONE,
	                                            on_signal_received,
	                                            NULL,
	                                            NULL);

	g_print("Monitoring %s.%s on %s %s (Ctrl-C to stop)\n",
	        iface_name, signal_name, dest, object);

	/* install SIGINT handler to break loop gracefully */
	monitor_interrupted = 0;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = monitor_sigint_handler;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;
	sigaction(SIGINT, &sa, &old_sa);

	/* run main context to dispatch signals until interrupted */
	ctx = g_main_context_default();
	while (!monitor_interrupted)
	{
		g_main_context_iteration(ctx, TRUE);
	}

	/* restore old handler */
	sigaction(SIGINT, &old_sa, NULL);

	g_dbus_connection_signal_unsubscribe(conn, sub_id);
	g_object_unref(conn);
	g_free(iface_name);

	g_print("\n");
	return 0;
}

/* ── BaconCommandInterceptor ───────────────────────────────────────── */

static gboolean
bacon_dbus_module_intercept_command(BaconCommandInterceptor *self,
                                   gpointer                pipeline,
                                   gint                   *exit_code)
{
	BaconPipeline *pl;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *argv;
	const gchar *cmd;
	const gchar *subcmd;

	(void)self;

	pl = BACON_PIPELINE(pipeline);
	stages = bacon_pipeline_get_stages(pl);
	if (stages == NULL || stages->len == 0)
		return FALSE;

	stage = g_ptr_array_index(stages, 0);
	argv = bacon_pipeline_stage_get_argv(stage);
	if (argv == NULL || argv->len == 0)
		return FALSE;

	cmd = g_ptr_array_index(argv, 0);
	if (cmd == NULL || strcmp(cmd, "dbus") != 0)
		return FALSE;

	/* dbus with no arguments — show help */
	if (argv->len < 2)
	{
		print_help();
		*exit_code = 0;
		return TRUE;
	}

	subcmd = g_ptr_array_index(argv, 1);

	/* dbus --help / dbus -h */
	if (strcmp(subcmd, "--help") == 0 || strcmp(subcmd, "-h") == 0)
	{
		print_help();
		*exit_code = 0;
		return TRUE;
	}

	/* dbus call */
	if (strcmp(subcmd, "call") == 0)
	{
		*exit_code = cmd_dbus_call(argv, 2);
		return TRUE;
	}

	/* dbus get */
	if (strcmp(subcmd, "get") == 0)
	{
		*exit_code = cmd_dbus_get(argv, 2);
		return TRUE;
	}

	/* dbus set */
	if (strcmp(subcmd, "set") == 0)
	{
		*exit_code = cmd_dbus_set(argv, 2);
		return TRUE;
	}

	/* dbus introspect */
	if (strcmp(subcmd, "introspect") == 0)
	{
		*exit_code = cmd_dbus_introspect(argv, 2);
		return TRUE;
	}

	/* dbus list-names */
	if (strcmp(subcmd, "list-names") == 0)
	{
		*exit_code = cmd_dbus_list_names(argv, 2);
		return TRUE;
	}

	/* dbus monitor */
	if (strcmp(subcmd, "monitor") == 0)
	{
		*exit_code = cmd_dbus_monitor(argv, 2);
		return TRUE;
	}

	g_printerr("dbus: unknown subcommand '%s'\n", subcmd);
	g_printerr("Run 'dbus --help' for usage.\n");
	*exit_code = 1;
	return TRUE;
}

static void
bacon_dbus_module_command_interceptor_init(BaconCommandInterceptorInterface *iface)
{
	iface->intercept_command = bacon_dbus_module_intercept_command;
}

/* ── BaconCompletionProvider ──────────────────────────────────────── */

static const gchar *dbus_subcommands[] =
{
	"call",
	"get",
	"set",
	"introspect",
	"list-names",
	"monitor",
	"--help",
	NULL
};

static GPtrArray *
bacon_dbus_module_complete(BaconCompletionProvider *provider,
                           const gchar            *line,
                           guint                   cursor_pos)
{
	GPtrArray *results;
	const gchar *rest;
	guint i;

	(void)provider;
	(void)cursor_pos;

	if (line == NULL)
		return NULL;

	/* "dbus <subcmd> " with a subcommand already present — complete --system flag */
	if (g_str_has_prefix(line, "dbus "))
	{
		rest = line + 5;

		/* skip leading spaces */
		while (*rest == ' ')
			rest++;

		/* if rest is empty, complete subcommands */
		if (*rest == '\0')
		{
			results = g_ptr_array_new_with_free_func(g_free);
			for (i = 0; dbus_subcommands[i] != NULL; i++)
				g_ptr_array_add(results, g_strdup(dbus_subcommands[i]));
			return results;
		}

		/* check if rest matches a partial subcommand */
		{
			gboolean has_space = FALSE;
			const gchar *p;

			/* check if there is a space after the first word in rest */
			for (p = rest; *p != '\0'; p++)
			{
				if (*p == ' ')
				{
					has_space = TRUE;
					break;
				}
			}

			if (!has_space)
			{
				/* partial subcommand — filter matches */
				results = g_ptr_array_new_with_free_func(g_free);
				for (i = 0; dbus_subcommands[i] != NULL; i++)
				{
					if (g_str_has_prefix(dbus_subcommands[i], rest))
						g_ptr_array_add(results, g_strdup(dbus_subcommands[i]));
				}
				if (results->len > 0)
					return results;
				g_ptr_array_unref(results);
				return NULL;
			}

			/* subcommand is complete; offer --system if not already present */
			if (strstr(line, "--system") == NULL)
			{
				const gchar *after_sub = p;
				while (*after_sub == ' ')
					after_sub++;

				/* only offer --system as the next token */
				if (*after_sub == '\0' || g_str_has_prefix("--system", after_sub))
				{
					results = g_ptr_array_new_with_free_func(g_free);
					g_ptr_array_add(results, g_strdup("--system"));
					return results;
				}
			}
		}

		return NULL;
	}

	/* partial "dbus" or shorter prefix like "dbu" */
	if (strcmp(line, "dbus") == 0 ||
	    (*line != '\0' && g_str_has_prefix("dbus", line)))
	{
		results = g_ptr_array_new_with_free_func(g_free);
		g_ptr_array_add(results, g_strdup("dbus"));
		return results;
	}

	return NULL;
}

static void
bacon_dbus_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_dbus_module_complete;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_dbus_module_activate(BaconModule *module)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(module);

	self->introspection_data = g_dbus_node_info_new_for_xml(introspection_xml, NULL);
	if (self->introspection_data == NULL)
	{
		g_warning("dbus module: failed to parse introspection XML");
		return FALSE;
	}

	return TRUE;
}

static void
bacon_dbus_module_deactivate(BaconModule *module)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(module);

	if (self->bus_owner_id > 0)
	{
		g_bus_unown_name(self->bus_owner_id);
		self->bus_owner_id = 0;
	}

	if (self->registration_id > 0 && self->connection != NULL)
	{
		g_dbus_connection_unregister_object(self->connection,
		                                     self->registration_id);
		self->registration_id = 0;
	}

	g_clear_pointer(&self->introspection_data, g_dbus_node_info_unref);
	self->connection = NULL;
	self->shell      = NULL;
}

static const gchar *
bacon_dbus_module_get_name(BaconModule *module)
{
	(void)module;
	return "dbus";
}

static const gchar *
bacon_dbus_module_get_description(BaconModule *module)
{
	(void)module;
	return "D-Bus session bus integration (com.bacon.Shell) and dbus client builtin";
}

/* ── BaconStartupShutdown ──────────────────────────────────────────── */

static void
bacon_dbus_module_on_startup(BaconStartupShutdown *iface,
                             gpointer              shell)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(iface);

	self->shell = BACON_SHELL(shell);

	self->bus_owner_id = g_bus_own_name(G_BUS_TYPE_SESSION,
	                                     "com.bacon.Shell",
	                                     G_BUS_NAME_OWNER_FLAGS_NONE,
	                                     on_bus_acquired,
	                                     on_name_acquired,
	                                     on_name_lost,
	                                     self,
	                                     NULL);
}

static void
bacon_dbus_module_on_shutdown(BaconStartupShutdown *iface,
                              gpointer              shell)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(iface);

	(void)shell;

	if (self->bus_owner_id > 0)
	{
		g_bus_unown_name(self->bus_owner_id);
		self->bus_owner_id = 0;
	}

	if (self->registration_id > 0 && self->connection != NULL)
	{
		g_dbus_connection_unregister_object(self->connection,
		                                     self->registration_id);
		self->registration_id = 0;
	}

	self->connection = NULL;
}

static void
bacon_dbus_module_startup_shutdown_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_dbus_module_on_startup;
	iface->on_shutdown = bacon_dbus_module_on_shutdown;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_dbus_module_finalize(GObject *object)
{
	BaconDbusModule *self = BACON_DBUS_MODULE(object);

	if (self->bus_owner_id > 0)
		g_bus_unown_name(self->bus_owner_id);

	g_clear_pointer(&self->introspection_data, g_dbus_node_info_unref);

	G_OBJECT_CLASS(bacon_dbus_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_dbus_module_class_init(BaconDbusModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_dbus_module_finalize;

	module_class->activate        = bacon_dbus_module_activate;
	module_class->deactivate      = bacon_dbus_module_deactivate;
	module_class->get_name        = bacon_dbus_module_get_name;
	module_class->get_description = bacon_dbus_module_get_description;
}

static void
bacon_dbus_module_init(BaconDbusModule *self)
{
	self->shell              = NULL;
	self->bus_owner_id       = 0;
	self->registration_id    = 0;
	self->connection         = NULL;
	self->introspection_data = NULL;
	self->monitor_sub_id     = 0;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_DBUS_MODULE;
}

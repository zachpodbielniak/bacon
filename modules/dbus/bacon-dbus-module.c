/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-dbus-module.c - D-Bus shell integration
 *
 * This module extends BaconModule and implements:
 *   - BaconStartupShutdown:  registers/unregisters D-Bus name
 *
 * On startup, registers the session bus name "com.bacon.Shell" and
 * exposes the following methods on /com/bacon/Shell:
 *   - GetCwd()           -> s (string)
 *   - GetHistory(n)      -> as (array of strings)
 *   - ListJobs()         -> a(usb) (array of (id, command, running))
 *   - Execute(command)   -> i (exit code)
 */

#define BACON_COMPILATION
#include "bacon-dbus-module.h"
#include <interfaces/bacon-startup-shutdown.h>
#include <core/bacon-shell.h>
#include <core/bacon-history.h>
#include <core/bacon-job-manager.h>
#include <bacon-types.h>

#include <gio/gio.h>
#include <gmodule.h>
#include <string.h>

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
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_dbus_module_startup_shutdown_init(BaconStartupShutdownInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconDbusModule, bacon_dbus_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_dbus_module_startup_shutdown_init))

/* ── D-Bus method handler ──────────────────────────────────────────── */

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
	return "D-Bus session bus integration (com.bacon.Shell)";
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
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_DBUS_MODULE;
}

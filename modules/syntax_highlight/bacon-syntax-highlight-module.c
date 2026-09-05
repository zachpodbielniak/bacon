/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-syntax-highlight-module.c - Command syntax highlighting
 *
 * This module extends BaconModule and implements:
 *   - BaconInputFilter:  colors the first word of input based on type
 *
 * Color scheme:
 *   green  (\033[32m) - valid external command
 *   red    (\033[31m) - command not found
 *   cyan   (\033[36m) - builtin command
 *   yellow (\033[33m) - alias
 */

#define BACON_COMPILATION
#include "bacon-syntax-highlight-module.h"
#include <interfaces/bacon-input-filter.h>
#include <interfaces/bacon-startup-shutdown.h>
#include <core/bacon-shell.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── ANSI color codes ──────────────────────────────────────────────── */

#define COLOR_GREEN  "\033[32m"
#define COLOR_RED    "\033[31m"
#define COLOR_CYAN   "\033[36m"
#define COLOR_YELLOW "\033[33m"
#define COLOR_RESET  "\033[0m"

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconSyntaxHighlightModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;         /* weak ref */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_syntax_highlight_module_input_filter_init(BaconInputFilterInterface *iface);
static void bacon_syntax_highlight_module_startup_init(BaconStartupShutdownInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconSyntaxHighlightModule, bacon_syntax_highlight_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_INPUT_FILTER,
	                      bacon_syntax_highlight_module_input_filter_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_syntax_highlight_module_startup_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/* callback data for builtin check */
typedef struct
{
	const gchar *name;
	gboolean     found;
} BuiltinCheckData;

static void
check_builtin_cb(gpointer key, gpointer value, gpointer user_data)
{
	BuiltinCheckData *data = user_data;

	(void)value;

	if (strcmp((const gchar *)key, data->name) == 0)
		data->found = TRUE;
}

static gboolean
is_builtin(BaconShell *shell, const gchar *name)
{
	BuiltinCheckData data;

	data.name  = name;
	data.found = FALSE;
	bacon_shell_foreach_builtin(shell, check_builtin_cb, &data);
	return data.found;
}

/*
 * classify_command:
 *
 * Determines the type of the first word and returns the
 * appropriate ANSI color escape.
 */
static const gchar *
classify_command(BaconShell *shell, const gchar *cmd)
{
	gchar *path;

	if (shell == NULL)
		return COLOR_RESET;

	/* check aliases first */
	if (bacon_shell_has_alias(shell, cmd))
		return COLOR_YELLOW;

	/* check builtins */
	if (is_builtin(shell, cmd))
		return COLOR_CYAN;

	/* check external commands */
	path = g_find_program_in_path(cmd);
	if (path != NULL)
	{
		g_free(path);
		return COLOR_GREEN;
	}

	/* not found */
	return COLOR_RED;
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_syntax_highlight_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}


/* ── BaconStartupShutdown ──────────────────────────────────────────────
 *
 * classify_command() needs the shell to tell a builtin/alias/function
 * from an external binary.  The field existed but was only ever set to
 * NULL, so every lookup took the shell == NULL branch and nothing was
 * ever coloured.  on_startup() is the only place the shell is handed to
 * a module, so capture it here.
 */

static void
bacon_syntax_highlight_module_on_startup(BaconStartupShutdown *iface,
                                         gpointer              shell)
{
	BaconSyntaxHighlightModule *self =
		BACON_SYNTAX_HIGHLIGHT_MODULE(iface);

	self->shell = (shell != NULL) ? BACON_SHELL(shell) : NULL;
}

static void
bacon_syntax_highlight_module_on_shutdown(BaconStartupShutdown *iface,
                                          gpointer              shell)
{
	BaconSyntaxHighlightModule *self =
		BACON_SYNTAX_HIGHLIGHT_MODULE(iface);

	(void)shell;
	self->shell = NULL;
}

static void
bacon_syntax_highlight_module_startup_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_syntax_highlight_module_on_startup;
	iface->on_shutdown = bacon_syntax_highlight_module_on_shutdown;
}

static void
bacon_syntax_highlight_module_deactivate(BaconModule *module)
{
	BaconSyntaxHighlightModule *self = BACON_SYNTAX_HIGHLIGHT_MODULE(module);

	self->shell = NULL;
}

static const gchar *
bacon_syntax_highlight_module_get_name(BaconModule *module)
{
	(void)module;
	return "syntax_highlight";
}

static const gchar *
bacon_syntax_highlight_module_get_description(BaconModule *module)
{
	(void)module;
	return "Real-time command syntax highlighting";
}

/* ── BaconInputFilter ──────────────────────────────────────────────── */

/*
 * filter_input:
 *
 * Extracts the first word (the command name) from input, classifies
 * it, and wraps it in the appropriate ANSI color escape sequence.
 */
static gchar *
bacon_syntax_highlight_module_filter_input(BaconInputFilter *filter,
                                           const gchar     *text,
                                           gsize            len,
                                           gsize           *out_len)
{
	BaconSyntaxHighlightModule *self = BACON_SYNTAX_HIGHLIGHT_MODULE(filter);
	const gchar *color;
	gchar *input;
	gchar *first_space;
	gchar *cmd;
	gchar *result;
	gsize  cmd_len;

	if (text == NULL || text[0] == '\0')
		return g_strdup("");

	input = (len > 0) ? g_strndup(text, len) : g_strdup(text);

	/* skip leading whitespace */
	cmd = input;
	while (*cmd == ' ' || *cmd == '\t')
		cmd++;

	if (*cmd == '\0')
	{
		if (out_len != NULL)
			*out_len = strlen(input);
		return input;
	}

	/* find end of first word */
	first_space = cmd;
	while (*first_space != '\0' && *first_space != ' ' && *first_space != '\t')
		first_space++;

	cmd_len = (gsize)(first_space - cmd);

	/* extract command name for classification */
	{
		gchar *cmd_name = g_strndup(cmd, cmd_len);
		color = classify_command(self->shell, cmd_name);
		g_free(cmd_name);
	}

	/* build colored output: leading ws + color(cmd) + rest */
	{
		gsize leading = (gsize)(cmd - input);
		result = g_strdup_printf("%.*s%s%.*s%s%s",
		                         (int)leading, input,
		                         color,
		                         (int)cmd_len, cmd,
		                         COLOR_RESET,
		                         first_space);
	}

	g_free(input);

	if (out_len != NULL)
		*out_len = strlen(result);

	return result;
}

static void
bacon_syntax_highlight_module_input_filter_init(BaconInputFilterInterface *iface)
{
	iface->filter_input = bacon_syntax_highlight_module_filter_input;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_syntax_highlight_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_syntax_highlight_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_syntax_highlight_module_class_init(BaconSyntaxHighlightModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_syntax_highlight_module_finalize;

	module_class->activate        = bacon_syntax_highlight_module_activate;
	module_class->deactivate      = bacon_syntax_highlight_module_deactivate;
	module_class->get_name        = bacon_syntax_highlight_module_get_name;
	module_class->get_description = bacon_syntax_highlight_module_get_description;
}

static void
bacon_syntax_highlight_module_init(BaconSyntaxHighlightModule *self)
{
	self->shell = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_SYNTAX_HIGHLIGHT_MODULE;
}

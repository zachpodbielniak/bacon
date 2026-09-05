/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-autosuggestions-module.c - Fish-style autosuggestions
 *
 * This module extends BaconModule and implements two interfaces:
 *   - BaconInputFilter:        appends gray ghost text from history
 *   - BaconCompletionProvider:  offers the current suggestion as a completion
 *
 * On each input, the module searches history for the most recent
 * command starting with the current input and renders the remainder
 * as dim gray text (ANSI 38;5;240).
 */

#define BACON_COMPILATION
#include "bacon-autosuggestions-module.h"
#include <interfaces/bacon-input-filter.h>
#include <interfaces/bacon-completion-provider.h>
#include <boxed/bacon-completion.h>
#include <core/bacon-shell.h>
#include <core/bacon-history.h>
#include <interfaces/bacon-startup-shutdown.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── ANSI escape codes for suggestion rendering ────────────────────── */

#define SUGGEST_COLOR_ON  "\033[38;5;240m"
#define SUGGEST_COLOR_OFF "\033[0m"

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconAutosuggestionsModule
{
	BaconModule  parent_instance;

	BaconShell  *shell;          /* weak ref, set via activate */
	gchar       *last_suggestion; /* most recent full suggestion */
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_autosuggestions_module_input_filter_init      (BaconInputFilterInterface      *iface);
static void bacon_autosuggestions_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */
static void bacon_autosuggestions_module_startup_init(BaconStartupShutdownInterface *iface);


G_DEFINE_FINAL_TYPE_WITH_CODE(BaconAutosuggestionsModule, bacon_autosuggestions_module, BACON_TYPE_MODULE,
	G_IMPLEMENT_INTERFACE(BACON_TYPE_INPUT_FILTER,
	                      bacon_autosuggestions_module_input_filter_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
	                      bacon_autosuggestions_module_completion_provider_init)
	G_IMPLEMENT_INTERFACE(BACON_TYPE_STARTUP_SHUTDOWN,
	                      bacon_autosuggestions_module_startup_init))

/* ── BaconStartupShutdown ──────────────────────────────────────────────
 *
 * This module dereferences self->shell, but the field was only ever set
 * to NULL: nothing handed the module a shell, so every shell-dependent
 * path silently did nothing.  on_startup() is where the shell is
 * offered, so capture it there.
 */

static void
bacon_autosuggestions_module_on_startup(BaconStartupShutdown *iface, gpointer shell)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(iface);

	self->shell = (shell != NULL) ? BACON_SHELL(shell) : NULL;
}

static void
bacon_autosuggestions_module_on_shutdown(BaconStartupShutdown *iface, gpointer shell)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(iface);

	(void)shell;
	self->shell = NULL;
}

static void
bacon_autosuggestions_module_startup_init(BaconStartupShutdownInterface *iface)
{
	iface->on_startup  = bacon_autosuggestions_module_on_startup;
	iface->on_shutdown = bacon_autosuggestions_module_on_shutdown;
}


/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_autosuggestions_module_activate(BaconModule *module)
{
	(void)module;
	return TRUE;
}

static void
bacon_autosuggestions_module_deactivate(BaconModule *module)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(module);

	g_clear_pointer(&self->last_suggestion, g_free);
	self->shell = NULL;
}

static const gchar *
bacon_autosuggestions_module_get_name(BaconModule *module)
{
	(void)module;
	return "autosuggestions";
}

static const gchar *
bacon_autosuggestions_module_get_description(BaconModule *module)
{
	(void)module;
	return "Fish-style autosuggestions from command history";
}

/* ── BaconInputFilter ──────────────────────────────────────────────── */

/*
 * filter_input:
 *
 * Searches history for the most recent command matching the current
 * input as a prefix.  If found, appends the remainder as gray ghost
 * text so the user sees what would be completed.
 */
static gchar *
bacon_autosuggestions_module_filter_input(BaconInputFilter *filter,
                                         const gchar     *text,
                                         gsize            len,
                                         gsize           *out_len)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(filter);
	BaconHistory *history;
	GPtrArray *matches;
	const gchar *match;
	gsize text_len;
	gchar *result;

	g_clear_pointer(&self->last_suggestion, g_free);

	if (text == NULL || text[0] == '\0')
		return g_strdup("");

	text_len = (len > 0) ? len : strlen(text);

	if (self->shell == NULL)
		return g_strndup(text, text_len);

	history = bacon_shell_get_history(self->shell);
	if (history == NULL)
		return g_strndup(text, text_len);

	/* search for prefix matches, most recent first */
	matches = bacon_history_search_prefix(history, text);
	if (matches == NULL || matches->len == 0)
	{
		if (matches != NULL)
			g_ptr_array_unref(matches);
		return g_strndup(text, text_len);
	}

	/* take the first (most recent) match */
	match = g_ptr_array_index(matches, 0);

	/* only suggest if the match is longer than current input */
	if (strlen(match) <= text_len)
	{
		g_ptr_array_unref(matches);
		return g_strndup(text, text_len);
	}

	/* save full suggestion for completion provider */
	self->last_suggestion = g_strdup(match);

	/* build: input + gray(remainder) + reset */
	result = g_strdup_printf("%.*s" SUGGEST_COLOR_ON "%s" SUGGEST_COLOR_OFF,
	                         (int)text_len, text,
	                         match + text_len);

	g_ptr_array_unref(matches);

	if (out_len != NULL)
		*out_len = strlen(result);

	return result;
}

static void
bacon_autosuggestions_module_input_filter_init(BaconInputFilterInterface *iface)
{
	iface->filter_input = bacon_autosuggestions_module_filter_input;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

/*
 * complete:
 *
 * If there is a current autosuggestion, offer it as a completion
 * candidate so the user can accept it (e.g. with Right arrow).
 */
static GPtrArray *
bacon_autosuggestions_module_complete(BaconCompletionProvider *provider,
                                     const gchar            *line,
                                     guint                   cursor_pos)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(provider);
	GPtrArray *results;

	(void)cursor_pos;

	if (self->last_suggestion == NULL)
		return NULL;

	/* only offer if suggestion starts with current line */
	if (!g_str_has_prefix(self->last_suggestion, line))
		return NULL;

	results = g_ptr_array_new_with_free_func(g_free);
	g_ptr_array_add(results, g_strdup(self->last_suggestion));

	return results;
}

static void
bacon_autosuggestions_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
	iface->complete = bacon_autosuggestions_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_autosuggestions_module_finalize(GObject *object)
{
	BaconAutosuggestionsModule *self = BACON_AUTOSUGGESTIONS_MODULE(object);

	g_free(self->last_suggestion);

	G_OBJECT_CLASS(bacon_autosuggestions_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_autosuggestions_module_class_init(BaconAutosuggestionsModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_autosuggestions_module_finalize;

	module_class->activate        = bacon_autosuggestions_module_activate;
	module_class->deactivate      = bacon_autosuggestions_module_deactivate;
	module_class->get_name        = bacon_autosuggestions_module_get_name;
	module_class->get_description = bacon_autosuggestions_module_get_description;
}

static void
bacon_autosuggestions_module_init(BaconAutosuggestionsModule *self)
{
	self->shell           = NULL;
	self->last_suggestion = NULL;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_AUTOSUGGESTIONS_MODULE;
}

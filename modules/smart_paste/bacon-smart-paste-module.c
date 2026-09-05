/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-smart-paste-module.c - Multi-line paste detection
 *
 * This module implements BaconInputFilter to detect when multiple
 * lines are pasted at once.  When the input text contains multiple
 * newlines (indicating a paste), it prompts the user for confirmation
 * before executing.
 */

#define BACON_COMPILATION
#include "bacon-smart-paste-module.h"
#include <interfaces/bacon-input-filter.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconSmartPasteModule
{
	BaconModule  parent_instance;

	gint64       last_newline_time;  /* monotonic time of last newline (us) */
};

/* time window for paste detection (microseconds) */
#define PASTE_WINDOW_US 50000  /* 50ms */

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_smart_paste_module_input_filter_init(BaconInputFilterInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconSmartPasteModule, bacon_smart_paste_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_INPUT_FILTER,
                          bacon_smart_paste_module_input_filter_init))

/* ── helpers ───────────────────────────────────────────────────────── */

/*
 * count_lines:
 *
 * Counts the number of newline-delimited lines in @text.
 */
static guint
count_lines(const gchar *text, gsize len)
{
	guint count = 0;
	gsize i;

	for (i = 0; i < len; i++)
	{
		if (text[i] == '\n')
			count++;
	}

	/* if the text doesn't end with a newline, there's one more line */
	if (len > 0 && text[len - 1] != '\n')
		count++;

	return count;
}

/*
 * prompt_confirm:
 *
 * Asks the user whether to execute the pasted lines.
 * Returns TRUE if the user confirms.
 */
static gboolean
prompt_confirm(guint num_lines)
{
	int ch;

	/*
	 * Multi-line paste detection only makes sense at an interactive
	 * prompt.  Under -c, a script or piped stdin there is nobody to
	 * answer, and the "paste" is just the script itself: prompting
	 * there consumed a line of the script as the answer and asked a
	 * question nothing would read.  Accept silently instead.
	 */
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
		return TRUE;

	g_printerr("Paste detected (%u lines). Execute? [y/N] ", num_lines);

	ch = fgetc(stdin);

	/* consume rest of line */
	if (ch != '\n' && ch != EOF)
	{
		int discard;
		while ((discard = fgetc(stdin)) != '\n' && discard != EOF)
			; /* drain */
	}

	return (ch == 'y' || ch == 'Y');
}

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_smart_paste_module_activate(BaconModule *module)
{
	BaconSmartPasteModule *self = BACON_SMART_PASTE_MODULE(module);

	self->last_newline_time = 0;
	return TRUE;
}

static void
bacon_smart_paste_module_deactivate(BaconModule *module)
{
	BaconSmartPasteModule *self = BACON_SMART_PASTE_MODULE(module);

	self->last_newline_time = 0;
}

static const gchar *
bacon_smart_paste_module_get_name(BaconModule *module)
{
	(void)module;
	return "smart_paste";
}

static const gchar *
bacon_smart_paste_module_get_description(BaconModule *module)
{
	(void)module;
	return "Detects multi-line pastes and asks for confirmation";
}

/* ── BaconInputFilter ──────────────────────────────────────────────── */

static gchar *
bacon_smart_paste_module_filter_input(BaconInputFilter *self,
                                     const gchar     *text,
                                     gsize            len,
                                     gsize           *out_len)
{
	BaconSmartPasteModule *mod = BACON_SMART_PASTE_MODULE(self);
	guint num_lines;
	gsize actual_len;

	if (text == NULL)
		return NULL;

	actual_len = (len > 0) ? len : strlen(text);

	/* check if text contains multiple lines */
	num_lines = count_lines(text, actual_len);

	if (num_lines <= 1)
	{
		mod->last_newline_time = g_get_monotonic_time();

		if (out_len != NULL)
			*out_len = actual_len;
		return g_strndup(text, actual_len);
	}

	/*
	 * Multiple lines detected.  Check timing to distinguish a
	 * paste from normal sequential line entry.  If the last
	 * newline was very recent (within PASTE_WINDOW_US), this is
	 * likely a paste.  But since we get the entire input at once
	 * in filter_input, having multiple newlines is itself a
	 * strong indicator of a paste event.
	 */

	if (!prompt_confirm(num_lines))
	{
		/*
		 * User declined — return the text without newlines so
		 * it can be edited in the readline buffer.  Replace
		 * newlines with semicolons for shell compatibility.
		 */
		gchar *result;
		gsize i;

		result = g_strndup(text, actual_len);
		for (i = 0; i < actual_len; i++)
		{
			if (result[i] == '\n')
				result[i] = ';';
		}

		/* strip trailing semicolons */
		while (actual_len > 0 && result[actual_len - 1] == ';')
		{
			result[actual_len - 1] = '\0';
			actual_len--;
		}

		if (out_len != NULL)
			*out_len = actual_len;
		return result;
	}

	/* user confirmed — pass through unchanged */
	mod->last_newline_time = g_get_monotonic_time();

	if (out_len != NULL)
		*out_len = actual_len;
	return g_strndup(text, actual_len);
}

static void
bacon_smart_paste_module_input_filter_init(BaconInputFilterInterface *iface)
{
	iface->filter_input = bacon_smart_paste_module_filter_input;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_smart_paste_module_finalize(GObject *object)
{
	G_OBJECT_CLASS(bacon_smart_paste_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_smart_paste_module_class_init(BaconSmartPasteModuleClass *klass)
{
	GObjectClass     *object_class = G_OBJECT_CLASS(klass);
	BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

	object_class->finalize = bacon_smart_paste_module_finalize;

	module_class->activate        = bacon_smart_paste_module_activate;
	module_class->deactivate      = bacon_smart_paste_module_deactivate;
	module_class->get_name        = bacon_smart_paste_module_get_name;
	module_class->get_description = bacon_smart_paste_module_get_description;
}

static void
bacon_smart_paste_module_init(BaconSmartPasteModule *self)
{
	self->last_newline_time = 0;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
	return BACON_TYPE_SMART_PASTE_MODULE;
}

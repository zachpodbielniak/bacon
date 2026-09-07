/* SPDX-License-Identifier: AGPL-3.0-or-later */

#define BACON_COMPILATION
#include "bacon-which-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"

#include <string.h>

/* Report shell namespaces before searching executable regular files. */
struct _BaconWhichCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconWhichCommand, bacon_which_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_which_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "which";
}

static const gchar *
bacon_which_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "which [-a] [--] name [name ...]";
}

static const gchar *
bacon_which_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Find aliases, shell functions, builtins, and PATH executables, in that order.\n"
		"  -a, --all      Print every match, including every matching PATH entry\n"
		"  -h, --help     Show help\n"
		"  --license      Show license\n"
		"  --             End options (options must precede names)\n"
		"Examples:\n  which ls cd\n  which -a printf\n  which -- -program\n"
		"Status: 0 all found, 1 any name missing, 2 invalid arguments.\n"
		"C REPL symbols are not shell commands and are not searched.";
}

static gint
bacon_which_command_run(BaconCommand *cmd,
					   gint argc,
					   gchar **argv,
					   gpointer shell,
					   GError **error)
{
	g_autoptr(GOptionContext) context = NULL;
	g_autoptr(GError) option_error = NULL;
	g_auto(GStrv) args = NULL;
	g_auto(GStrv) names = NULL;
	gboolean all = FALSE;
	gboolean help = FALSE;
	gboolean license = FALSE;
	GOptionEntry options[] = {
		{ "all", 'a', 0, G_OPTION_ARG_NONE, &all, "Print all matches", NULL },
		{ "help", 'h', 0, G_OPTION_ARG_NONE, &help, "Show help", NULL },
		{ "license", 0, 0, G_OPTION_ARG_NONE, &license, "Show license", NULL },
		{ G_OPTION_REMAINING, 0, 0, G_OPTION_ARG_FILENAME_ARRAY, &names, NULL, "NAME" },
		{ NULL, 0, 0, 0, NULL, NULL, NULL }
	};
	BaconShell *self;
	const gchar *path;
	gint i;
	gint status = 0;

	(void)error;
	if (argc < 1 || argv == NULL)
		return 2;
	/* Parse a copy: GOption removes options, but callers own their argv. */
	args = g_strdupv(argv);
	context = g_option_context_new("name [name ...]");
	g_option_context_set_help_enabled(context, FALSE);
	g_option_context_set_strict_posix(context, TRUE);
	g_option_context_add_main_entries(context, options, NULL);
	if (!g_option_context_parse_strv(context, &args, &option_error)) {
		g_printerr("which: %s\n", option_error->message);
		return 2;
	}
	if (help) {
		g_print("Usage: %s\n%s\n", bacon_which_command_get_usage(cmd),
				bacon_which_command_get_help(cmd));
		return 0;
	}
	if (license) {
		g_print("which (bacon): GNU Affero General Public License version 3 or later\n"
				"SPDX-License-Identifier: AGPL-3.0-or-later\n"
				"https://www.gnu.org/licenses/agpl-3.0.html\n");
		return 0;
	}
	if (names == NULL || names[0] == NULL) {
		g_printerr("which: usage: %s\n", bacon_which_command_get_usage(cmd));
		return 2;
	}
	if (shell == NULL || !BACON_IS_SHELL(shell)) {
		g_printerr("which: shell context required\n");
		return 2;
	}
	self = BACON_SHELL(shell);
	path = bacon_environment_get(bacon_shell_get_environment(self), "PATH");
	for (i = 0; names[i] != NULL; i++) {
		const gchar *name = names[i];
		gboolean found = FALSE;
		gboolean slash = strchr(name, '/') != NULL;
		g_auto(GStrv) dirs = NULL;
		guint j;

		/* Explicit paths bypass all shell namespaces and PATH. */
		if (!slash && *name != '\0') {
			const gchar *alias = bacon_shell_get_alias(self, name);

			if (alias != NULL) {
				g_print("%s is aliased to '%s'\n", name, alias);
				found = TRUE;
				if (!all)
					continue;
			}
			if (bacon_shell_has_function(self, name)) {
				g_print("%s is a shell function\n", name);
				found = TRUE;
				if (!all)
					continue;
			}
			if (bacon_shell_get_builtin(self, name) != NULL) {
				g_print("%s is a shell builtin\n", name);
				found = TRUE;
				if (!all)
					continue;
			}
		}
		/* g_strsplit("") produces no entries; an empty PATH means cwd. */
		if (slash || (path != NULL && *path == '\0'))
			dirs = g_strsplit(".", ":", -1);
		else if (path != NULL)
			dirs = g_strsplit(path, ":", -1);
		for (j = 0; dirs != NULL && dirs[j] != NULL && *name != '\0'; j++) {
			g_autofree gchar *candidate = NULL;

			candidate = slash ? g_strdup(name) :
				g_build_filename(*dirs[j] != '\0' ? dirs[j] : ".", name, NULL);
			/* File-test flags are ORed, so these must be separate tests. */
			if (g_file_test(candidate, G_FILE_TEST_IS_REGULAR) &&
				g_file_test(candidate, G_FILE_TEST_IS_EXECUTABLE)) {
				g_print("%s\n", candidate);
				found = TRUE;
				if (!all)
					break;
			}
		}
		if (!found) {
			g_printerr("which: %s: not found\n", name);
			status = 1;
		}
	}
	return status;
}

static void
bacon_which_command_class_init(BaconWhichCommandClass *klass)
{
	BaconCommandClass *command_class = BACON_COMMAND_CLASS(klass);

	command_class->run = bacon_which_command_run;
	command_class->get_name = bacon_which_command_get_name;
	command_class->get_usage = bacon_which_command_get_usage;
	command_class->get_help = bacon_which_command_get_help;
}

static void
bacon_which_command_init(BaconWhichCommand *self)
{
	(void)self;
}

BaconWhichCommand *
bacon_which_command_new(void)
{
	return g_object_new(BACON_TYPE_WHICH_COMMAND, NULL);
}

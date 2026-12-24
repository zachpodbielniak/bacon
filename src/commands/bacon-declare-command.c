/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-declare-command.c - declare/typeset builtin: declare variables
 *                           with attributes
 *
 * Supports:
 *   declare [-aAirx] [-p] [name[=value] ...]
 *   -i  integer attribute
 *   -r  readonly attribute
 *   -x  export attribute
 *   -a  indexed array (placeholder)
 *   -A  associative array (placeholder)
 *   -p  print declarations
 */

#define BACON_COMPILATION
#include "bacon-declare-command.h"
#include "../core/bacon-shell.h"
#include "../core/bacon-environment.h"
#include "../core/bacon-subshell-private.h"
#include "../bacon-types.h"

#include <string.h>

/* ---- Module-level attribute tables ---- */

static GHashTable *readonly_vars;  /* name -> "1" */
static GHashTable *integer_vars;   /* name -> "1" */

static void
ensure_tables(void)
{
	if (readonly_vars == NULL)
		readonly_vars = g_hash_table_new_full(g_str_hash, g_str_equal,
		                                      g_free, NULL);
	if (integer_vars == NULL)
		integer_vars = g_hash_table_new_full(g_str_hash, g_str_equal,
		                                     g_free, NULL);
}

gboolean
bacon_declare_is_readonly(const gchar *name)
{
	ensure_tables();
	return g_hash_table_contains(readonly_vars, name);
}

void
bacon_declare_set_readonly(const gchar *name)
{
	ensure_tables();
	g_hash_table_replace(readonly_vars, g_strdup(name),
	                     GINT_TO_POINTER(1));
}

gboolean
bacon_declare_is_integer(const gchar *name)
{
	ensure_tables();
	return g_hash_table_contains(integer_vars, name);
}

void
bacon_declare_set_integer(const gchar *name)
{
	ensure_tables();
	g_hash_table_replace(integer_vars, g_strdup(name),
	                     GINT_TO_POINTER(1));
}

GVariant *
bacon_declare_save_state(void)
{
	ensure_tables();
	return g_variant_new("(@aay@aay)", bacon_state_from_names(readonly_vars),
	                     bacon_state_from_names(integer_vars));
}

void
bacon_declare_restore_state(GVariant *state)
{
	g_autoptr(GVariant) readonly = NULL;
	g_autoptr(GVariant) integer = NULL;

	ensure_tables();
	g_variant_get(state, "(@aay@aay)", &readonly, &integer);
	bacon_state_to_names(readonly, readonly_vars);
	bacon_state_to_names(integer, integer_vars);
}

/* ---- GObject boilerplate ---- */

struct _BaconDeclareCommand
{
	BaconCommand parent_instance;
};

G_DEFINE_FINAL_TYPE(BaconDeclareCommand, bacon_declare_command, BACON_TYPE_COMMAND)

static const gchar *
bacon_declare_command_get_name(BaconCommand *cmd)
{
	(void)cmd;
	return "declare";
}

static const gchar *
bacon_declare_command_get_usage(BaconCommand *cmd)
{
	(void)cmd;
	return "declare [-aAirx] [-p] [name[=value] ...]";
}

static const gchar *
bacon_declare_command_get_help(BaconCommand *cmd)
{
	(void)cmd;
	return "Declare variables and give them attributes.";
}

/* Print all exported variables (fallback when no env object) */
static void
print_all_exported(void)
{
	gchar **envp;
	gchar **p;

	envp = g_get_environ();
	for (p = envp; *p != NULL; p++)
		g_print("declare -x %s\n", *p);
	g_strfreev(envp);
}

static gint
bacon_declare_command_run(BaconCommand  *cmd,
                          gint          argc,
                          gchar       **argv,
                          gpointer      shell_ptr,
                          GError      **error)
{
	BaconShell *shell;
	BaconEnvironment *env;
	gboolean flag_print = FALSE;
	gboolean flag_readonly = FALSE;
	gboolean flag_export = FALSE;
	gboolean flag_integer = FALSE;
	gboolean flag_array = FALSE;
	gboolean flag_assoc = FALSE;
	gboolean flag_nameref = FALSE;
	gint i;
	gint ret = 0;

	(void)cmd;

	ensure_tables();

	shell = (shell_ptr != NULL) ? BACON_SHELL(shell_ptr) : NULL;
	env = (shell != NULL) ? bacon_shell_get_environment(shell) : NULL;

	/* Parse options */
	i = 1;
	while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
		const gchar *p;

		if (g_strcmp0(argv[i], "--") == 0) {
			i++;
			break;
		}

		for (p = argv[i] + 1; *p != '\0'; p++) {
			switch (*p) {
			case 'p':
				flag_print = TRUE;
				break;
			case 'r':
				flag_readonly = TRUE;
				break;
			case 'x':
				flag_export = TRUE;
				break;
			case 'i':
				flag_integer = TRUE;
				break;
			case 'a':
				flag_array = TRUE;
				break;
			case 'A':
				flag_assoc = TRUE;
				break;
			case 'n':
				flag_nameref = TRUE;
				break;
			default:
				g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
				            "declare: -%c: invalid option", *p);
				return 2;
			}
		}
		i++;
	}

	/* -a and -A are mutually exclusive */
	if (flag_array && flag_assoc) {
		g_set_error(error, BACON_ERROR, BACON_ERROR_EXEC,
		            "declare: cannot use -a and -A simultaneously");
		return 2;
	}

	/* No operands: print variables */
	if (i >= argc || flag_print) {
		if (flag_print && i < argc) {
			/* Print specific variables */
			for (; i < argc; i++) {
				const gchar *val = NULL;

				if (env != NULL)
					val = bacon_environment_get(env, argv[i]);
				if (val == NULL)
					val = g_getenv(argv[i]);

				if (val != NULL)
					g_print("declare -- %s=\"%s\"\n",
					        argv[i], val);
				else
					g_printerr("declare: %s: not found\n",
					           argv[i]);
			}
		} else if (i >= argc) {
			/* Print all variables */
			if (env != NULL) {
				gchar **strv;
				gchar **p;

				strv = bacon_environment_to_strv(env);
				for (p = strv; p != NULL && *p != NULL; p++)
					g_print("declare -- %s\n", *p);
				g_strfreev(strv);
			} else {
				print_all_exported();
			}
		}
		return 0;
	}

	/* Process name[=value] operands */
	for (; i < argc; i++) {
		gchar *eq;
		gchar *name;
		const gchar *value;

		eq = strchr(argv[i], '=');
		if (eq != NULL) {
			name = g_strndup(argv[i], (gsize)(eq - argv[i]));
			value = eq + 1;
		} else {
			name = g_strdup(argv[i]);
			value = NULL;
		}

		/* Check readonly before setting */
		if (bacon_declare_is_readonly(name)) {
			g_printerr("declare: %s: readonly variable\n", name);
			ret = 1;
			g_free(name);
			continue;
		}

		/*
		 * -n: nameref.  `declare -n r=v` makes r a reference to v:
		 * reads of $r resolve to $v and writes to r mutate v.  The
		 * nameref itself holds no value, so do not set it as a plain
		 * variable.  Without a value operand (`declare -n r`) the
		 * reference target is empty (resolves to unset).
		 */
		if (flag_nameref && env != NULL) {
			bacon_environment_set_nameref(env, name,
			                             value != NULL ? value : "");
			g_free(name);
			continue;
		}

		/* -A: create / populate associative array */
		if (flag_assoc && env != NULL) {
			if (bacon_environment_get_assoc(env, name) == NULL) {
				GHashTable *empty;

				empty = g_hash_table_new_full(
				    g_str_hash, g_str_equal,
				    g_free, g_free);
				bacon_environment_set_assoc(env, name, empty);
				g_hash_table_destroy(empty);
			}
			g_free(name);
			continue;
		}

		/* -a: create / populate indexed array */
		if (flag_array && env != NULL) {
			if (value != NULL && *value == '(') {
				/* declare -a arr=(val1 val2 ...) */
				const gchar *vp;
				const gchar *vend;
				GPtrArray *elems;

				vp = value + 1;
				vend = value + strlen(value);
				elems = g_ptr_array_new_with_free_func(g_free);

				while (vp < vend) {
					GString *elem;

					while (vp < vend &&
					       (*vp == ' ' || *vp == '\t'))
						vp++;
					if (vp >= vend || *vp == ')')
						break;

					elem = g_string_new(NULL);
					while (vp < vend &&
					       *vp != ')' &&
					       *vp != ' ' &&
					       *vp != '\t')
					{
						g_string_append_c(elem, *vp);
						vp++;
					}
					g_ptr_array_add(elems,
					    g_string_free(elem, FALSE));
				}

				bacon_environment_set_array(env, name, elems);
				g_ptr_array_unref(elems);
			} else {
				/* declare -a arr — just ensure empty array */
				if (bacon_environment_get_array(env,
				                                name) == NULL)
				{
					GPtrArray *empty;

					empty = g_ptr_array_new_with_free_func(
					    g_free);
					bacon_environment_set_array(env, name,
					                             empty);
					g_ptr_array_unref(empty);
				}
			}
			g_free(name);
			continue;
		}

		/* Set the value if provided */
		if (value != NULL) {
			if (env != NULL)
				bacon_environment_set(env, name, value);
			else
				g_setenv(name, value, TRUE);
		}

		/* Apply attributes */
		if (flag_export) {
			if (env != NULL) {
				bacon_environment_export(env, name);
				if (value != NULL)
					g_setenv(name, value, TRUE);
			} else if (value != NULL) {
				g_setenv(name, value, TRUE);
			}
		}

		if (flag_readonly)
			bacon_declare_set_readonly(name);

		if (flag_integer)
			bacon_declare_set_integer(name);

		g_free(name);
	}

	return ret;
}

static void
bacon_declare_command_class_init(BaconDeclareCommandClass *klass)
{
	BaconCommandClass *cmd_class;

	cmd_class = BACON_COMMAND_CLASS(klass);
	cmd_class->run       = bacon_declare_command_run;
	cmd_class->get_name  = bacon_declare_command_get_name;
	cmd_class->get_usage = bacon_declare_command_get_usage;
	cmd_class->get_help  = bacon_declare_command_get_help;
}

static void
bacon_declare_command_init(BaconDeclareCommand *self)
{
	(void)self;
}

BaconDeclareCommand *
bacon_declare_command_new(void)
{
	return g_object_new(BACON_TYPE_DECLARE_COMMAND, NULL);
}

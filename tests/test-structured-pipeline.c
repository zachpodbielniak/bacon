/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-structured-pipeline.c - Which pipelines the module takes, and which it
 * leaves to the programs of the same name.  The module is a file that is
 * loaded, so its source is made a part of the test. */

#include "../modules/structured_pipeline/bacon-structured-pipeline-module.c"

#include <core/bacon-builtins.h>
#include <core/bacon-environment.h>
#include <core/bacon-shell.h>
#include <module/bacon-module-manager.h>

typedef struct {
	const gchar *command;  /* its output goes to $r */
	const gchar *output;
	gint         status;
} PipelineCase;

static BaconShell *
new_shell(void)
{
	BaconShell *shell = bacon_shell_new(BACON_FLAG_NONE);
	BaconModule *module = g_object_new(bacon_structured_pipeline_module_get_type(), NULL);
	BaconModuleManager *manager = bacon_shell_get_module_manager(shell);

	bacon_shell_register_default_builtins(shell);
	g_assert_true(bacon_module_manager_register(manager, module));
	bacon_module_manager_activate_all(manager);
	g_object_unref(module);
	return shell;
}

static void
print_plain(const gchar *text)
{
	fputs(text, stdout);
}

static void
check(const PipelineCase *cases, guint n_cases)
{
	g_autoptr(BaconShell) shell = new_shell();
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autofree gchar *directory = g_dir_make_tmp("bacon-structured-XXXXXX", NULL);
	g_autofree gchar *path = g_build_filename(directory, "out", NULL);
	guint i;

	bacon_environment_set(env, "out", path);
	for (i = 0; i < n_cases; i++) {
		g_autofree gchar *command = NULL;
		g_autofree gchar *output = NULL;
		GPrintFunc print;
		gint status;

		/* in the shell itself, where the module is */
		command = g_strdup_printf("{ %s; } > \"$out\"", cases[i].command);
		/* GTest makes a comment of what is printed: the next verb could
		 * not read it */
		print = g_set_print_handler(print_plain);
		status = bacon_shell_execute_line(shell, command);
		fflush(stdout);
		g_set_print_handler(print);
		g_assert_true(g_file_get_contents(path, &output, NULL, NULL));
		g_test_message("%s", cases[i].command);
		g_assert_cmpstr(output, ==, cases[i].output);
		g_assert_cmpint(status, ==, cases[i].status);
	}
	unlink(path);
	rmdir(directory);
}

/* `sort` printed nothing as the last command of a pipeline. */
static void
test_sort_is_a_program(void)
{
	static const PipelineCase cases[] = {
		{ "printf 'b\\na\\n' | sort", "a\nb\n", 0 },
		{ "printf 'a\\nb\\n' | sort -r", "b\na\n", 0 },
		{ "printf 'b\\na\\n' | cat | sort", "a\nb\n", 0 },
		{ "printf 'b\\na\\n' | sort | head -n 1", "a\n", 0 },
		{ "printf 'b\\na\\n' | sort --no-such-option 2>/dev/null", "", 2 }
	};

	check(cases, G_N_ELEMENTS(cases));
}

/* Where rows come in it is still the other name of sort-by. */
static void
test_sort_of_rows(void)
{
	static const PipelineCase cases[] = {
		{ "echo '[{\"n\":2},{\"n\":1}]' | from-json | sort n", "[{\"n\":1},{\"n\":2}]\n", 0 },
		{ "echo '[{\"n\":1},{\"n\":2}]' | from-json | sort-by n --desc", "[{\"n\":2},{\"n\":1}]\n", 0 },
		{ "echo '[{\"n\":1},{\"n\":2}]' | from-json | sort n --desc | where n == 2", "[{\"n\":2}]\n", 0 }
	};

	check(cases, G_N_ELEMENTS(cases));
}

/* The scanner knows `select` as the start of a loop, which waited for a
 * "done".  Without "in" it is none. */
static void
test_select_of_rows(void)
{
	static const PipelineCase cases[] = {
		{ "echo '[{\"n\":2,\"m\":1}]' | from-json | select n | to-table --no-header; echo z", "2\nz\n", 0 }
	};

	check(cases, G_N_ELEMENTS(cases));
}

/* A completion that is offered is one the module runs. */
static void
test_completion(void)
{
	g_autoptr(BaconShell) shell = new_shell();
	BaconModuleManager *manager = bacon_shell_get_module_manager(shell);
	g_autoptr(GPtrArray) found = bacon_module_manager_dispatch_completion(manager, "sort", 4);
	guint i;

	g_assert_nonnull(found);
	for (i = 0; i < found->len; i++)
		g_assert_cmpstr(g_ptr_array_index(found, i), !=, "sort");
}

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add_func("/structured-pipeline/sort-is-a-program", test_sort_is_a_program);
	g_test_add_func("/structured-pipeline/sort-of-rows", test_sort_of_rows);
	g_test_add_func("/structured-pipeline/select-of-rows", test_select_of_rows);
	g_test_add_func("/structured-pipeline/completion", test_completion);
	return g_test_run();
}

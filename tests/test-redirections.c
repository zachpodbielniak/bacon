/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-redirections.c - Tests for I/O redirection handling:
 *   Tokenizer: 2>&1, >&2, 2>&N, >&N
 *   Parser/AST: correct mode, source_fd, target
 *   Execution: file redirects, fd duplication, builtin + external,
 *              combined redirects, append, input redirects
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>

#include "../src/bacon-types.h"
#include "../src/core/bacon-shell.h"
#include "../src/core/bacon-parser.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-pipeline.h"
#include "../src/core/bacon-pipeline-stage.h"
#include "../src/commands/bacon-command.h"
#include "../src/commands/bacon-echo-command.h"
#include "../src/commands/bacon-export-command.h"
#include "../src/commands/bacon-read-command.h"
#include "../src/commands/bacon-true-command.h"
#include "../src/commands/bacon-false-command.h"
#include "../src/boxed/bacon-token.h"
#include "../src/boxed/bacon-redirection.h"

/* ---- Helpers ---- */

static BaconShell *
make_shell(void)
{
	BaconShell *shell;

	shell = bacon_shell_new(0);
	bacon_shell_register_builtin(shell, "echo",
		BACON_COMMAND(bacon_echo_command_new()));
	bacon_shell_register_builtin(shell, "export",
		BACON_COMMAND(g_object_new(BACON_TYPE_EXPORT_COMMAND, NULL)));
	bacon_shell_register_builtin(shell, "read",
		BACON_COMMAND(bacon_read_command_new()));
	bacon_shell_register_builtin(shell, "true",
		BACON_COMMAND(bacon_true_command_new()));
	bacon_shell_register_builtin(shell, "false",
		BACON_COMMAND(bacon_false_command_new()));

	return shell;
}

static GPtrArray *
tokenize(BaconShell *shell, const gchar *input)
{
	BaconParser *parser;
	GPtrArray *tokens;

	parser = bacon_parser_new(shell);
	tokens = bacon_parser_tokenize(parser, input);
	g_object_unref(parser);

	return tokens;
}

static gchar *
make_tmpfile(void)
{
	gchar *path = NULL;
	gint fd;

	fd = g_file_open_tmp("bacon-redir-XXXXXX", &path, NULL);
	g_assert_cmpint(fd, >=, 0);
	close(fd);

	return path;
}

static gchar *
read_file(const gchar *path)
{
	gchar *contents = NULL;
	gsize len;

	g_file_get_contents(path, &contents, &len, NULL);

	return contents;
}

/* ================================================================
 *                    TOKENIZER TESTS
 * ================================================================ */

/* ---- 2>&1 tokenizes as REDIRECT_ERR + WORD("&1") ---- */

static void
test_tokenizer_2_redir_ampersand_1(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	tokens = tokenize(shell, "echo hello 2>&1");

	/* WORD("echo"), WORD("hello"), REDIRECT_ERR("2>&"), WORD("&1"), EOF */
	g_assert_cmpuint(tokens->len, ==, 5);

	tok = g_ptr_array_index(tokens, 2);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_ERR);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "2>&");

	tok = g_ptr_array_index(tokens, 3);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_WORD);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "&1");

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ---- >&2 tokenizes as REDIRECT_OUT + WORD("&2") ---- */

static void
test_tokenizer_redir_ampersand_2(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	tokens = tokenize(shell, "echo msg >&2");

	/* WORD("echo"), WORD("msg"), REDIRECT_OUT(">"), WORD("&2"), EOF */
	g_assert_cmpuint(tokens->len, ==, 5);

	tok = g_ptr_array_index(tokens, 2);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_OUT);

	tok = g_ptr_array_index(tokens, 3);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_WORD);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "&2");

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ---- 2>&0 (redirect stderr to stdin fd) ---- */

static void
test_tokenizer_2_redir_ampersand_0(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	tokens = tokenize(shell, "cmd 2>&0");

	g_assert_cmpuint(tokens->len, ==, 4);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_ERR);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "2>&");

	tok = g_ptr_array_index(tokens, 2);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_WORD);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "&0");

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ---- 2>&1 is NOT tokenized as & (background) ---- */

static void
test_tokenizer_2_redir_not_background(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;
	guint i;

	shell = make_shell();
	tokens = tokenize(shell, "echo hello 2>&1");

	/* Ensure no AMPERSAND token exists */
	for (i = 0; i < tokens->len; i++) {
		tok = g_ptr_array_index(tokens, i);
		g_assert_cmpint(bacon_token_get_token_type(tok), !=,
		                 BACON_TOKEN_AMPERSAND);
	}

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ---- Combined: >/file 2>&1 ---- */

static void
test_tokenizer_combined_redir(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	tokens = tokenize(shell, "cmd >/tmp/out 2>&1");

	/* WORD("cmd"), REDIRECT_OUT(">"), WORD("/tmp/out"),
	 * REDIRECT_ERR("2>&"), WORD("&1"), EOF */
	g_assert_cmpuint(tokens->len, ==, 6);

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_OUT);

	tok = g_ptr_array_index(tokens, 2);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "/tmp/out");

	tok = g_ptr_array_index(tokens, 3);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_ERR);

	tok = g_ptr_array_index(tokens, 4);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "&1");

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ---- 2>&12 multi-digit fd target ---- */

static void
test_tokenizer_multidigit_fd_target(void)
{
	BaconShell *shell;
	GPtrArray *tokens;
	BaconToken *tok;

	shell = make_shell();
	tokens = tokenize(shell, "cmd 2>&12");

	tok = g_ptr_array_index(tokens, 1);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_REDIRECT_ERR);

	tok = g_ptr_array_index(tokens, 2);
	g_assert_cmpint(bacon_token_get_token_type(tok), ==,
	                 BACON_TOKEN_WORD);
	g_assert_cmpstr(bacon_token_get_text(tok), ==, "&12");

	g_ptr_array_unref(tokens);
	g_object_unref(shell);
}

/* ================================================================
 *                    PARSER / AST TESTS
 * ================================================================ */

/* ---- 2>&1 parses as fd=2 ERR_OUTPUT target="&1" ---- */

static void
test_parser_2_redir_1(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *pipelines;
	BaconPipeline *pipeline;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *redirs;
	BaconRedirection *redir;
	GError *error = NULL;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	pipelines = bacon_parser_parse(parser, "echo test 2>&1", &error);
	g_assert_no_error(error);
	g_assert_nonnull(pipelines);
	g_assert_cmpuint(pipelines->len, >=, 1);

	pipeline = g_ptr_array_index(pipelines, 0);
	stages = bacon_pipeline_get_stages(pipeline);
	stage = g_ptr_array_index(stages, 0);
	redirs = bacon_pipeline_stage_get_redirections(stage);
	g_assert_cmpuint(redirs->len, ==, 1);

	redir = g_ptr_array_index(redirs, 0);
	g_assert_cmpint(redir->mode, ==, BACON_REDIR_ERR_OUTPUT);
	g_assert_cmpint(redir->source_fd, ==, 2);
	g_assert_cmpstr(redir->target, ==, "&1");

	g_ptr_array_unref(pipelines);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- >&2 parses as fd=1 OUTPUT target="&2" ---- */

static void
test_parser_redir_2(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *pipelines;
	BaconPipeline *pipeline;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *redirs;
	BaconRedirection *redir;
	GError *error = NULL;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	pipelines = bacon_parser_parse(parser, "echo msg >&2", &error);
	g_assert_no_error(error);
	g_assert_nonnull(pipelines);

	pipeline = g_ptr_array_index(pipelines, 0);
	stages = bacon_pipeline_get_stages(pipeline);
	stage = g_ptr_array_index(stages, 0);
	redirs = bacon_pipeline_stage_get_redirections(stage);
	g_assert_cmpuint(redirs->len, ==, 1);

	redir = g_ptr_array_index(redirs, 0);
	g_assert_cmpint(redir->mode, ==, BACON_REDIR_OUTPUT);
	g_assert_cmpint(redir->source_fd, ==, 1);
	g_assert_cmpstr(redir->target, ==, "&2");

	g_ptr_array_unref(pipelines);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ---- >/file 2>&1 parses as two redirections ---- */

static void
test_parser_combined_stdout_stderr(void)
{
	BaconShell *shell;
	BaconParser *parser;
	GPtrArray *pipelines;
	BaconPipeline *pipeline;
	GPtrArray *stages;
	BaconPipelineStage *stage;
	GPtrArray *redirs;
	BaconRedirection *r0;
	BaconRedirection *r1;
	GError *error = NULL;

	shell = make_shell();
	parser = bacon_parser_new(shell);

	pipelines = bacon_parser_parse(parser,
		"echo both >/tmp/out 2>&1", &error);
	g_assert_no_error(error);
	g_assert_nonnull(pipelines);

	pipeline = g_ptr_array_index(pipelines, 0);
	stages = bacon_pipeline_get_stages(pipeline);
	stage = g_ptr_array_index(stages, 0);
	redirs = bacon_pipeline_stage_get_redirections(stage);
	g_assert_cmpuint(redirs->len, ==, 2);

	r0 = g_ptr_array_index(redirs, 0);
	g_assert_cmpint(r0->mode, ==, BACON_REDIR_OUTPUT);
	g_assert_cmpint(r0->source_fd, ==, 1);
	g_assert_cmpstr(r0->target, ==, "/tmp/out");

	r1 = g_ptr_array_index(redirs, 1);
	g_assert_cmpint(r1->mode, ==, BACON_REDIR_ERR_OUTPUT);
	g_assert_cmpint(r1->source_fd, ==, 2);
	g_assert_cmpstr(r1->target, ==, "&1");

	g_ptr_array_unref(pipelines);
	g_object_unref(parser);
	g_object_unref(shell);
}

/* ================================================================
 *               EXECUTION TESTS — BUILTIN
 * ================================================================ */

/* ---- builtin echo > file ---- */

static void
test_exec_builtin_stdout_to_file(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	cmd = g_strdup_printf("echo redirected_output > %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(g_str_has_prefix(contents, "redirected_output"));
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- builtin echo >> file (append) ---- */

static void
test_exec_builtin_stdout_append(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	cmd = g_strdup_printf("echo line1 > %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	cmd = g_strdup_printf("echo line2 >> %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "line1") != NULL);
	g_assert_true(strstr(contents, "line2") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- builtin echo >&2 (stdout to stderr) ---- */

static void
test_exec_builtin_stdout_to_stderr(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *contents;
	int saved_stderr;
	int fd;

	shell = make_shell();
	tmpfile = make_tmpfile();

	/* Redirect the shell process's stderr to a file so we can
	 * verify that >&2 actually writes to fd 2. */
	fd = open(tmpfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	g_assert_cmpint(fd, >=, 0);
	saved_stderr = dup(STDERR_FILENO);
	dup2(fd, STDERR_FILENO);
	close(fd);

	bacon_shell_execute_line(shell, "echo stderr_output >&2");

	/* Restore stderr */
	fflush(stderr);
	dup2(saved_stderr, STDERR_FILENO);
	close(saved_stderr);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "stderr_output") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- builtin echo >/file 2>&1 (both to file) ---- */

static void
test_exec_builtin_both_to_file(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	cmd = g_strdup_printf("echo combined > %s 2>&1", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "combined") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- builtin echo 2>&1 (no-op, should not crash) ---- */

static void
test_exec_builtin_stderr_to_stdout_noop(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	/* 2>&1 with no stderr output — should silently succeed */
	ret = bacon_shell_execute_line(shell, "echo normal 2>&1");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

/* ---- builtin echo 2>/file (stderr to file, stdout unchanged) ---- */

static void
test_exec_builtin_stderr_to_file(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	/* echo writes to stdout only; stderr file should be empty */
	cmd = g_strdup_printf("echo hello 2> %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	/* echo doesn't write to stderr, so file should be empty */
	g_assert_nonnull(contents);
	g_assert_cmpuint(strlen(contents), ==, 0);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ================================================================
 *               EXECUTION TESTS — EXTERNAL COMMANDS
 * ================================================================ */

/* ---- external: /bin/echo > file ---- */

static void
test_exec_external_stdout_to_file(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	cmd = g_strdup_printf("/bin/echo ext_output > %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "ext_output") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- external: ls /nonexistent 2>&1 (stderr merged) ---- */

static void
test_exec_external_stderr_merge(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;

	shell = make_shell();
	tmpfile = make_tmpfile();

	/* ls /nonexistent writes error to stderr; 2>&1 merges into stdout;
	 * > file captures both */
	cmd = g_strdup_printf("ls /nonexistent___bacon_test > %s 2>&1", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	/* Should contain the error message in the file */
	g_assert_true(strstr(contents, "nonexistent") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ---- external: cat < infile > outfile (input + output) ---- */

static void
test_exec_external_input_and_output(void)
{
	BaconShell *shell;
	gchar *infile;
	gchar *outfile;
	gchar *cmd;
	gchar *contents;
	int fd;

	shell = make_shell();
	infile = make_tmpfile();
	outfile = make_tmpfile();

	/* Write test data to input file */
	fd = open(infile, O_WRONLY | O_TRUNC);
	(void)write(fd, "input_data\n", 11);
	close(fd);

	cmd = g_strdup_printf("cat < %s > %s", infile, outfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(outfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "input_data") != NULL);
	g_free(contents);

	unlink(infile);
	unlink(outfile);
	g_free(infile);
	g_free(outfile);
	g_object_unref(shell);
}

/* ---- external: neovim-style filter: (cat) < in > out 2>&1 ---- */

static void
test_exec_external_neovim_filter(void)
{
	BaconShell *shell;
	gchar *infile;
	gchar *outfile;
	gchar *cmd;
	gchar *contents;
	int fd;

	shell = make_shell();
	infile = make_tmpfile();
	outfile = make_tmpfile();

	fd = open(infile, O_WRONLY | O_TRUNC);
	(void)write(fd, "neovim_filter_data\n", 19);
	close(fd);

	cmd = g_strdup_printf("(cat) < %s > %s 2>&1", infile, outfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(outfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "neovim_filter_data") != NULL);
	g_free(contents);

	unlink(infile);
	unlink(outfile);
	g_free(infile);
	g_free(outfile);
	g_object_unref(shell);
}

/* ---- external: sort < in > out 2>&1 (neovim sort filter) ---- */

static void
test_exec_external_sort_filter(void)
{
	BaconShell *shell;
	gchar *infile;
	gchar *outfile;
	gchar *cmd;
	gchar *contents;
	int fd;

	shell = make_shell();
	infile = make_tmpfile();
	outfile = make_tmpfile();

	fd = open(infile, O_WRONLY | O_TRUNC);
	(void)write(fd, "cherry\napple\nbanana\n", 20);
	close(fd);

	cmd = g_strdup_printf("(sort) < %s > %s 2>&1", infile, outfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(outfile);
	g_assert_nonnull(contents);
	/* sort should produce alphabetical order */
	g_assert_true(strstr(contents, "apple") != NULL);
	/* "apple" should come before "cherry" */
	{
		gchar *apple_pos;
		gchar *cherry_pos;

		apple_pos = strstr(contents, "apple");
		cherry_pos = strstr(contents, "cherry");
		g_assert_true(apple_pos < cherry_pos);
	}
	g_free(contents);

	unlink(infile);
	unlink(outfile);
	g_free(infile);
	g_free(outfile);
	g_object_unref(shell);
}

/* ================================================================
 *              EXECUTION TESTS — FD RESTORE INTEGRITY
 * ================================================================ */

/* ---- after redirect, fds are properly restored ---- */

static void
test_exec_fd_restore_after_redirect(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;
	gchar *tmpfile2;
	gchar *cmd2;
	gchar *contents2;

	shell = make_shell();
	tmpfile = make_tmpfile();
	tmpfile2 = make_tmpfile();

	/* First: redirect to file */
	cmd = g_strdup_printf("echo first > %s", tmpfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	/* Second: redirect to DIFFERENT file — should NOT go to first file */
	cmd2 = g_strdup_printf("echo second > %s", tmpfile2);
	bacon_shell_execute_line(shell, cmd2);
	g_free(cmd2);

	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "first") != NULL);
	/* "second" must NOT appear in first file */
	g_assert_true(strstr(contents, "second") == NULL);
	g_free(contents);

	contents2 = read_file(tmpfile2);
	g_assert_nonnull(contents2);
	g_assert_true(strstr(contents2, "second") != NULL);
	g_free(contents2);

	unlink(tmpfile);
	unlink(tmpfile2);
	g_free(tmpfile);
	g_free(tmpfile2);
	g_object_unref(shell);
}

/* ---- multiple sequential redirects do not leak fds ---- */

static void
test_exec_sequential_redirects_stable(void)
{
	BaconShell *shell;
	gchar *tmpfile;
	gchar *cmd;
	gchar *contents;
	gint i;

	shell = make_shell();
	tmpfile = make_tmpfile();

	/* Run many redirected commands in sequence; fds should not leak */
	for (i = 0; i < 50; i++) {
		cmd = g_strdup_printf("echo iter_%d > %s", i, tmpfile);
		bacon_shell_execute_line(shell, cmd);
		g_free(cmd);
	}

	/* Last write should be iter_49 */
	contents = read_file(tmpfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "iter_49") != NULL);
	g_free(contents);

	unlink(tmpfile);
	g_free(tmpfile);
	g_object_unref(shell);
}

/* ================================================================
 *                EDGE CASE TESTS
 * ================================================================ */

/* ---- 2> /dev/null (suppress stderr) ---- */

static void
test_exec_stderr_to_devnull(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell,
		"ls /nonexistent___bacon_test 2>/dev/null");
	/* ls fails, but stderr is suppressed */
	g_assert_cmpint(ret, !=, 0);

	g_object_unref(shell);
}

/* ---- > /dev/null (suppress stdout) ---- */

static void
test_exec_stdout_to_devnull(void)
{
	BaconShell *shell;
	gint ret;

	shell = make_shell();

	ret = bacon_shell_execute_line(shell, "echo suppressed > /dev/null");
	g_assert_cmpint(ret, ==, 0);

	g_object_unref(shell);
}

/* ---- input redirect: < file ---- */

static void
test_exec_input_redirect(void)
{
	BaconShell *shell;
	gchar *infile;
	gchar *outfile;
	gchar *cmd;
	gchar *contents;
	int fd;

	shell = make_shell();
	infile = make_tmpfile();
	outfile = make_tmpfile();

	fd = open(infile, O_WRONLY | O_TRUNC);
	(void)write(fd, "input_line\n", 11);
	close(fd);

	cmd = g_strdup_printf("cat < %s > %s", infile, outfile);
	bacon_shell_execute_line(shell, cmd);
	g_free(cmd);

	contents = read_file(outfile);
	g_assert_nonnull(contents);
	g_assert_true(strstr(contents, "input_line") != NULL);
	g_free(contents);

	unlink(infile);
	unlink(outfile);
	g_free(infile);
	g_free(outfile);
	g_object_unref(shell);
}

/* ================================================================
 *                        MAIN
 * ================================================================ */

int
main(int argc, char **argv)
{
	g_test_init(&argc, &argv, NULL);

	/* Tokenizer tests */
	g_test_add_func("/redir/tokenizer/2-redir-amp-1",
	                test_tokenizer_2_redir_ampersand_1);
	g_test_add_func("/redir/tokenizer/redir-amp-2",
	                test_tokenizer_redir_ampersand_2);
	g_test_add_func("/redir/tokenizer/2-redir-amp-0",
	                test_tokenizer_2_redir_ampersand_0);
	g_test_add_func("/redir/tokenizer/not-background",
	                test_tokenizer_2_redir_not_background);
	g_test_add_func("/redir/tokenizer/combined",
	                test_tokenizer_combined_redir);
	g_test_add_func("/redir/tokenizer/multidigit-fd",
	                test_tokenizer_multidigit_fd_target);

	/* Parser / AST tests */
	g_test_add_func("/redir/parser/2-redir-1",
	                test_parser_2_redir_1);
	g_test_add_func("/redir/parser/redir-2",
	                test_parser_redir_2);
	g_test_add_func("/redir/parser/combined-stdout-stderr",
	                test_parser_combined_stdout_stderr);

	/* Execution tests — builtins */
	g_test_add_func("/redir/exec/builtin-stdout-to-file",
	                test_exec_builtin_stdout_to_file);
	g_test_add_func("/redir/exec/builtin-stdout-append",
	                test_exec_builtin_stdout_append);
	g_test_add_func("/redir/exec/builtin-stdout-to-stderr",
	                test_exec_builtin_stdout_to_stderr);
	g_test_add_func("/redir/exec/builtin-both-to-file",
	                test_exec_builtin_both_to_file);
	g_test_add_func("/redir/exec/builtin-stderr-to-stdout-noop",
	                test_exec_builtin_stderr_to_stdout_noop);
	g_test_add_func("/redir/exec/builtin-stderr-to-file",
	                test_exec_builtin_stderr_to_file);

	/* Execution tests — external commands */
	g_test_add_func("/redir/exec/external-stdout-to-file",
	                test_exec_external_stdout_to_file);
	g_test_add_func("/redir/exec/external-stderr-merge",
	                test_exec_external_stderr_merge);
	g_test_add_func("/redir/exec/external-input-and-output",
	                test_exec_external_input_and_output);
	g_test_add_func("/redir/exec/external-neovim-filter",
	                test_exec_external_neovim_filter);
	g_test_add_func("/redir/exec/external-sort-filter",
	                test_exec_external_sort_filter);

	/* FD integrity tests */
	g_test_add_func("/redir/exec/fd-restore-after-redirect",
	                test_exec_fd_restore_after_redirect);
	g_test_add_func("/redir/exec/sequential-redirects-stable",
	                test_exec_sequential_redirects_stable);

	/* Edge cases */
	g_test_add_func("/redir/exec/stderr-to-devnull",
	                test_exec_stderr_to_devnull);
	g_test_add_func("/redir/exec/stdout-to-devnull",
	                test_exec_stdout_to_devnull);
	g_test_add_func("/redir/exec/input-redirect",
	                test_exec_input_redirect);

	return g_test_run();
}

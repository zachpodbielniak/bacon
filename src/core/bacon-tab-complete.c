/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-tab-complete.c - Readline tab completion engine */

#define BACON_COMPILATION
#include "bacon-tab-complete.h"
#include "bacon-shell.h"
#include "bacon-environment.h"
#include "bacon-c-detect.h"
#include "../module/bacon-module-manager.h"
#include "../boxed/bacon-completion.h"

#include <gio/gio.h>
#include <stdio.h>
#include <readline/readline.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>

/*
 * rl_full_quoting_desired (quote a match without readline treating it
 * as a filename: no stat, no appended slash) is new in readline 8.3.
 * Older readline (Ubuntu 24.04 ships 8.2) has no equivalent switch, so
 * there the request is dropped and file candidates are inserted
 * unquoted rather than the build failing.
 */
#if defined(RL_READLINE_VERSION) && RL_READLINE_VERSION >= 0x0803
#define BACON_RL_SET_FULL_QUOTING(v) (rl_full_quoting_desired = (v))
#else
#define BACON_RL_SET_FULL_QUOTING(v) ((void)(v))
#endif

/* ---- Static shell reference for readline callbacks ---- */

static BaconShell *_complete_shell = NULL;

/*
 * Completion source tracking for space-append behavior.
 * Set by bacon_tab_complete_generate(), read by readline_generator().
 *
 * NONE: variables and C symbols; COMMANDS: shell-quoted command names.
 * FILES: native paths, with directory suffixes already supplied.
 * BASH: provider text; BASH_FILES: raw paths needing shell quoting.
 * Bash providers also supply nospace policy through their completion spec.
 */
typedef enum {
    COMPLETE_SOURCE_NONE,
    COMPLETE_SOURCE_COMMANDS,
    COMPLETE_SOURCE_FILES,
    COMPLETE_SOURCE_BASH,
    COMPLETE_SOURCE_BASH_FILES
} CompleteSource;

static CompleteSource _gen_source = COMPLETE_SOURCE_NONE;
static gboolean _gen_bash_nospace;
static gboolean _gen_expand_tilde;

/* ---- Shell keyword lists ---- */

static const gchar *bash_keywords[] = {
    "if", "then", "elif", "else", "fi",
    "for", "in", "do", "done",
    "while", "until",
    "case", "esac",
    "function", "select",
    "time", "coproc",
    NULL
};

/* ---- GLib common function prefixes (for C context) ---- */

static const gchar *glib_func_prefixes[] = {
    "g_print", "g_printerr", "g_warning", "g_error", "g_message",
    "g_debug", "g_info", "g_critical",
    "g_malloc", "g_malloc0", "g_realloc", "g_free",
    "g_new", "g_new0", "g_renew",
    "g_strdup", "g_strdup_printf", "g_strndup",
    "g_strconcat", "g_strjoin", "g_strstrip",
    "g_strsplit", "g_strfreev", "g_strjoinv",
    "g_string_new", "g_string_append", "g_string_free",
    "g_list_append", "g_list_prepend", "g_list_remove",
    "g_list_free", "g_list_length", "g_list_nth",
    "g_slist_append", "g_slist_prepend", "g_slist_free",
    "g_hash_table_new", "g_hash_table_insert", "g_hash_table_lookup",
    "g_hash_table_remove", "g_hash_table_destroy",
    "g_ptr_array_new", "g_ptr_array_add", "g_ptr_array_free",
    "g_array_new", "g_array_append_val", "g_array_free",
    "g_file_get_contents", "g_file_set_contents",
    "g_spawn_async", "g_spawn_sync",
    "g_object_new", "g_object_unref", "g_object_ref",
    "g_signal_connect", "g_signal_emit",
    "g_main_loop_new", "g_main_loop_run", "g_main_loop_quit",
    "g_idle_add", "g_timeout_add",
    "g_return_if_fail", "g_return_val_if_fail",
    "g_assert", "g_assert_not_reached",
    "g_autoptr", "g_steal_pointer", "g_clear_pointer",
    "g_variant_new", "g_variant_get", "g_variant_unref",
    "g_key_file_new", "g_key_file_load_from_file",
    "g_date_time_new_now_utc", "g_date_time_new_now_local",
    "printf", "fprintf", "sprintf", "snprintf",
    "strlen", "strcmp", "strncmp", "strcpy", "strncpy",
    "memcpy", "memset", "memmove",
    "malloc", "calloc", "realloc", "free",
    "fopen", "fclose", "fread", "fwrite",
    NULL
};

static const gchar *c_keywords[] = {
    "if", "else", "for", "while", "do", "switch",
    "case", "default", "break", "continue", "return",
    "goto", "sizeof", "typeof",
    NULL
};

/* ---- Helper: extract the current word being completed ---- */

/**
 * completion_command_start:
 * @line: input buffer
 * @cursor_pos: bounded cursor byte offset
 *
 * Scan shell syntax without expanding or executing it. Separators in
 * quotes, escaped characters and completed substitutions belong to their
 * enclosing word. An unfinished substitution has its own command context.
 *
 * Returns: byte offset of the simple command containing the cursor
 */
static guint
completion_command_start(const gchar *line, guint cursor_pos)
{
	typedef struct {
		guint start;
		gchar quote;
	} CompletionFrame;
	g_autoptr(GArray) stack = g_array_new(FALSE, FALSE, sizeof(CompletionFrame));
	guint start = 0;
	guint i;
	gchar quote = 0;

	/* C calls and declarations have their own parenthesis/semicolon
	 * grammar; keep their function-completion context intact. */
	if (bacon_c_detect_looks_like_c(line))
		return 0;

	for (i = 0; i < cursor_pos; i++) {
		gchar c = line[i];

		if (c == '\\' && quote != '\'' && i + 1 < cursor_pos) {
			i++;
			continue;
		}
		if (quote == '\'') {
			if (c == quote)
				quote = 0;
			continue;
		}
		if (c == '(' && (quote == 0 || (i > 0 && line[i - 1] == '$'))) {
			CompletionFrame frame = { start, quote };
			g_array_append_val(stack, frame);
			quote = 0;
			start = i + 1;
			continue;
		}
		if (quote != 0) {
			if (c == quote)
				quote = 0;
			continue;
		}
		if (c == '\'' || c == '"') {
			quote = c;
			continue;
		}
		if (c == ')' && stack->len > 0) {
			CompletionFrame frame = g_array_index(stack, CompletionFrame, stack->len - 1);
			start = frame.start;
			quote = frame.quote;
			g_array_set_size(stack, stack->len - 1);
			continue;
		}
		if (c == ';' || c == '\n' || c == '|' ||
			(c == '&' && (i == 0 || (line[i - 1] != '>' && line[i - 1] != '<')) &&
			 (i + 1 == cursor_pos || line[i + 1] != '>'))) {
			start = i + 1;
		}
	}
	/* Leading environment assignments are not the provider's command.
	 * Skip their raw words without evaluating substitutions or values. */
	while (start < cursor_pos) {
		guint end;
		while (start < cursor_pos && g_ascii_isspace(line[start]))
			start++;
		end = start;
		if (end >= cursor_pos || (!g_ascii_isalpha(line[end]) && line[end] != '_'))
			break;
		while (end < cursor_pos && (g_ascii_isalnum(line[end]) || line[end] == '_'))
			end++;
		if (end >= cursor_pos || line[end] != '=')
			break;
		quote = 0;
		for (end++; end < cursor_pos; end++) {
			gchar c = line[end];
			if (c == '\\' && quote != '\'' && end + 1 < cursor_pos) {
				end++;
				continue;
			}
			if (quote != 0) {
				if (c == quote)
					quote = 0;
			} else if (c == '\'' || c == '"') {
				quote = c;
			} else if (g_ascii_isspace(c)) {
				break;
			}
		}
		if (end == cursor_pos)
			break;
		start = end;
	}
	return start;
}

/**
 * extract_word:
 * @line: the full input line
 * @cursor_pos: byte offset of cursor
 * @word_start: (out): byte offset where the word begins
 *
 * Returns: (transfer full): the partial word at cursor, or empty string.
 */
static gchar *
extract_word(const gchar *line,
             guint        cursor_pos,
             guint       *word_start)
{
    guint start;

    if (cursor_pos == 0 || line[0] == '\0') {
        *word_start = 0;
        return g_strdup("");
    }

    /* Scan forwards: escaped separators and spaces inside quotes belong
     * to the same shell word, even while the quote is unfinished. */
    {
        guint i;
        gchar quote = 0;

        start = completion_command_start(line, cursor_pos);
        for (i = start; i < cursor_pos; i++) {
            gchar c = line[i];

            if (c == '\\' && quote != '\'' && i + 1 < cursor_pos) {
                if (quote == 0 || strchr("$`\"\\\n", line[i + 1]) != NULL)
                    i++;
                continue;
            }
            if (quote != 0) {
                if (c == quote)
                    quote = 0;
            } else if (c == '\'' || c == '\"') {
                quote = c;
            } else if (strchr(" \t\n|;&()<>", c) != NULL) {
                start = i + 1;
            }
        }
    }

    *word_start = start;
    return g_strndup(line + start, cursor_pos - start);
}

/* Remove shell quoting without evaluating substitutions.  Completion must
 * never execute text while trying to locate a filename. */
static char *
completion_dequote(char *text, int quote_char)
{
    GString *result = g_string_new(NULL);
    gchar quote = 0;
    const gchar *p;

    (void)quote_char;
    for (p = text; *p != '\0'; p++) {
        if (*p == '\\' && quote != '\'' && p[1] != '\0' &&
            (quote == 0 || strchr("$`\"\\\n", p[1]) != NULL)) {
            p++;
            if (*p != '\n')
                g_string_append_c(result, *p);
        } else if (quote != 0 && *p == quote) {
            quote = 0;
        } else if (quote == 0 && (*p == '\'' || *p == '\"')) {
            quote = *p;
        } else {
            g_string_append_c(result, *p);
        }
    }
    return g_string_free(result, FALSE);
}

static int
completion_char_is_quoted(char *text, int index)
{
    gint i;
    gchar quote = 0;

    for (i = 0; i < index; i++) {
        if (text[i] == '\\' && quote != '\'' && text[i + 1] != '\0' &&
            (quote == 0 || strchr("$`\"\\\n", text[i + 1]) != NULL)) {
            if (++i == index)
                return 1;
        } else if (quote != 0) {
            if (text[i] == quote)
                quote = 0;
        } else if (text[i] == '\'' || text[i] == '\"') {
            quote = text[i];
        }
    }
    return quote != 0;
}

static char *
completion_quote(char *text, int match_type, char *quote_char)
{
    GString *result = g_string_new(NULL);
    const gchar *p;
    gchar quote = *quote_char;

    (void)match_type;
    /* Supply balanced syntax ourselves, including for directory matches. */
    if (quote != 0)
        g_string_append_c(result, quote);
    for (p = text; *p != '\0'; p++) {
        if (quote == '\'') {
            if (*p == '\'')
                g_string_append(result, "'\\''");
            else
                g_string_append_c(result, *p);
        } else if (quote == 0 && *p == '\n') {
            g_string_append(result, "'\n'");
        } else {
            if ((quote == '\"' && strchr("$`\"\\", *p) != NULL) ||
                (quote == 0 && strchr(" \t\r\\\"'`$&;|<>(){}[]*?!#~", *p) != NULL &&
                 !(*p == '~' && p == text && _gen_expand_tilde)))
                g_string_append_c(result, '\\');
            g_string_append_c(result, *p);
        }
    }
    if (quote != 0)
        g_string_append_c(result, quote);
    return g_string_free(result, FALSE);
}

/* ---- Context detection ---- */

/**
 * is_at_command_position:
 * @line: input line
 * @word_start: byte offset where current word begins
 *
 * Returns %TRUE if the word at @word_start is in command position
 * (first word, or first word after |, ;, &&, ||, (, or `).
 */
static gboolean
is_at_command_position(const gchar *line,
                       guint        word_start)
{
    gint i;

    /* Skip whitespace backward from word_start */
    i = (gint)word_start - 1;
    while (i >= 0 && (line[i] == ' ' || line[i] == '\t'))
        i--;

    /* At start of line -> command position */
    if (i < 0)
        return TRUE;

    /* After operator -> command position */
    if (line[i] == '|' || line[i] == ';' || line[i] == '(' ||
        line[i] == '`' || line[i] == '\n')
        return TRUE;

    /* After && or || */
    if (i >= 1 && ((line[i] == '&' && line[i - 1] == '&') ||
                   (line[i] == '|' && line[i - 1] == '|')))
        return TRUE;

    return FALSE;
}

BaconCompleteContext
bacon_tab_complete_detect_context(const gchar *line,
                                  guint        cursor_pos,
                                  guint       *word_start)
{
    gchar *word;
    BaconCompleteContext ctx;
	guint command_start;

    g_return_val_if_fail(line != NULL, BACON_COMPLETE_COMMAND);

	cursor_pos = MIN(cursor_pos, strlen(line));
	command_start = completion_command_start(line, cursor_pos);

    word = extract_word(line, cursor_pos, word_start);

    /* $VAR completion */
    if (word[0] == '$') {
        ctx = BACON_COMPLETE_VARIABLE;
        g_free(word);
        return ctx;
    }

    /* Check if the whole line so far looks like C code */
    if (cursor_pos > 0) {
        gchar *prefix;

		prefix = g_strndup(line + command_start,
						  *word_start >= command_start ? *word_start - command_start : 0);
        if (prefix[0] != '\0') {
            gchar *stripped;

            stripped = g_strstrip(g_strdup(prefix));
            if (stripped[0] != '\0' && bacon_c_detect_looks_like_c(stripped)) {
                g_free(stripped);
                g_free(prefix);
                g_free(word);
                return BACON_COMPLETE_C_FUNC;
            }
            g_free(stripped);
        }
        g_free(prefix);
    }

    /* Outside C code, arguments remain filenames even when their names
     * resemble C types (for example, rm GATES.md or rm int). */
	if (*word_start < command_start ||
		!is_at_command_position(line + command_start, *word_start - command_start)) {
        g_free(word);
        return BACON_COMPLETE_ARGUMENT;
    }

    /* Check if this word looks like a C type start */
    if (bacon_c_detect_is_type_start(word)) {
        ctx = BACON_COMPLETE_C_TYPE;
        g_free(word);
        return ctx;
    }

    /* Partial GObject type pattern (G + uppercase) — for mid-word completion
     * bacon_c_detect_is_type_start requires a trailing delimiter, but during
     * tab completion the user is still typing. */
    if (word[0] == 'G' && word[1] != '\0' && g_ascii_isupper(word[1])) {
        ctx = BACON_COMPLETE_C_TYPE;
        g_free(word);
        return ctx;
    }

    /* Command position? */
	if (is_at_command_position(line + command_start, *word_start - command_start)) {
        ctx = BACON_COMPLETE_COMMAND;
        g_free(word);
        return ctx;
    }

    /* Default: argument (file/directory) completion */
    ctx = BACON_COMPLETE_ARGUMENT;
    g_free(word);
    return ctx;
}

/* ---- Completion generators ---- */

static void
add_if_prefix(GPtrArray   *results,
              const gchar *candidate,
              const gchar *prefix,
              gsize        prefix_len)
{
    if (prefix_len == 0 ||
        strncmp(candidate, prefix, prefix_len) == 0)
    {
        /* Deduplicate */
        guint i;

        for (i = 0; i < results->len; i++) {
            if (g_strcmp0(g_ptr_array_index(results, i), candidate) == 0)
                return;
        }
        g_ptr_array_add(results, g_strdup(candidate));
    }
}

/* Collect alias names */
static void
collect_alias_cb(gpointer key,
                 gpointer value G_GNUC_UNUSED,
                 gpointer user_data)
{
    GPtrArray **args;
    const gchar *prefix;
    gsize prefix_len;

    args = (GPtrArray **)user_data;
    prefix = (const gchar *)args[1];
    prefix_len = GPOINTER_TO_SIZE(args[2]);

    add_if_prefix(args[0], (const gchar *)key, prefix, prefix_len);
}

/* Collect builtin names */
static void
collect_builtin_cb(gpointer key,
                   gpointer value G_GNUC_UNUSED,
                   gpointer user_data)
{
    GPtrArray **args;
    const gchar *prefix;
    gsize prefix_len;

    args = (GPtrArray **)user_data;
    prefix = (const gchar *)args[1];
    prefix_len = GPOINTER_TO_SIZE(args[2]);

    add_if_prefix(args[0], (const gchar *)key, prefix, prefix_len);
}

/**
 * complete_commands:
 *
 * Generates command completions: builtins, aliases, shell keywords,
 * and PATH executables.
 */
static void
complete_commands(GPtrArray  *results,
                  const gchar *prefix,
                  BaconShell  *shell)
{
    gsize prefix_len;
    guint i;

    prefix_len = strlen(prefix);

    /* Builtins */
    {
        GPtrArray *args[3];

        args[0] = results;
        args[1] = (GPtrArray *)prefix;
        args[2] = GSIZE_TO_POINTER(prefix_len);

        bacon_shell_foreach_builtin(shell, collect_builtin_cb, args);
    }

    /* Aliases */
    {
        GPtrArray *args[3];

        args[0] = results;
        args[1] = (GPtrArray *)prefix;
        args[2] = GSIZE_TO_POINTER(prefix_len);

        bacon_shell_foreach_alias(shell, collect_alias_cb, args);
    }

    /* Shell keywords */
    for (i = 0; bash_keywords[i] != NULL; i++)
        add_if_prefix(results, bash_keywords[i], prefix, prefix_len);

    /* PATH executables — from the shell's cached listing, not a
     * readdir/stat of every PATH directory on each Tab. */
    {
        GPtrArray *names;
        guint n;

        names = bacon_shell_list_path_commands(shell);
        if (names != NULL) {
            for (n = 0; n < names->len; n++)
                add_if_prefix(results,
                              g_ptr_array_index(names, n),
                              prefix, prefix_len);
        }
    }

    /* C type keywords — also valid as "commands" in bacon's hybrid mode */
    for (i = 0; bacon_c_type_keywords[i] != NULL; i++)
        add_if_prefix(results, bacon_c_type_keywords[i], prefix, prefix_len);
}

/**
 * complete_variables:
 *
 * Generates variable name completions for $prefix.
 */
static void
complete_variables(GPtrArray  *results,
                   const gchar *prefix,
                   BaconShell  *shell)
{
    BaconEnvironment *env;
    gchar **all_vars;
    gchar **v;
    const gchar *var_prefix;
    gsize var_prefix_len;

    env = bacon_shell_get_environment(shell);
    all_vars = bacon_environment_to_strv(env);

    /* prefix is "$FOO" — skip the $ for matching */
    var_prefix = prefix + 1;
    var_prefix_len = strlen(var_prefix);

    for (v = all_vars; v != NULL && *v != NULL; v++) {
        gchar *eq;
        gchar *name;

        eq = strchr(*v, '=');
        if (eq == NULL)
            continue;

        name = g_strndup(*v, (gsize)(eq - *v));

        if (var_prefix_len == 0 ||
            strncmp(name, var_prefix, var_prefix_len) == 0)
        {
            gchar *completion;

            /* Return $NAME so it replaces the whole word */
            completion = g_strdup_printf("$%s", name);
            add_if_prefix(results, completion, prefix, strlen(prefix));
            g_free(completion);
        }

        g_free(name);
    }

    g_strfreev(all_vars);

    /* Special variables */
    {
        static const gchar *specials[] = {
            "$?", "$!", "$$", "$#", "$@", "$*", "$0", NULL
        };
        guint i;

        for (i = 0; specials[i] != NULL; i++)
            add_if_prefix(results, specials[i], prefix, strlen(prefix));
    }
}

/**
 * complete_files:
 *
 * Generates file and directory completions for the given prefix.
 * Handles tilde expansion and relative/absolute paths.
 */
static void
complete_files(GPtrArray   *results,
               const gchar *prefix,
               gboolean     executables_only)
{
    gchar *dir_part;
    gchar *file_part;
    gchar *expanded_dir;
    const gchar *slash;
    DIR *dir;
    gsize file_part_len;

    /* Split into directory and file parts */
    slash = strrchr(prefix, '/');
    if (slash != NULL) {
        dir_part = g_strndup(prefix, (gsize)(slash - prefix) + 1);
        file_part = g_strdup(slash + 1);
    } else {
        dir_part = g_strdup(".");
        file_part = g_strdup(prefix);
    }

    /* Expand tilde in dir_part */
    if (_gen_expand_tilde && dir_part[0] == '~') {
        const gchar *home;

        home = g_get_home_dir();
        if (home != NULL) {
            if (dir_part[1] == '\0' || dir_part[1] == '/') {
                expanded_dir = g_strconcat(home, dir_part + 1, NULL);
            } else {
                expanded_dir = g_strdup(dir_part);
            }
        } else {
            expanded_dir = g_strdup(dir_part);
        }
    } else {
        expanded_dir = g_strdup(dir_part);
    }

    file_part_len = strlen(file_part);

    dir = opendir(expanded_dir);
    if (dir != NULL) {
        struct dirent *ent;

        while ((ent = readdir(dir)) != NULL) {
            gchar *completion;
            g_autofree gchar *full = NULL;
            struct stat st;
            const gchar *suffix;

            /* Skip . and .. unless user typed a dot */
            if (ent->d_name[0] == '.' && file_part[0] != '.')
                continue;

            if (file_part_len > 0 &&
                strncmp(ent->d_name, file_part, file_part_len) != 0)
                continue;

            /* Classify the resolved path, following directory symlinks. */
            full = g_build_filename(expanded_dir, ent->d_name, NULL);
            if (stat(full, &st) != 0) {
                if (executables_only)
                    continue;
                suffix = "";
            } else {
                if (executables_only && !S_ISDIR(st.st_mode) &&
                    (!S_ISREG(st.st_mode) || access(full, X_OK) != 0))
                    continue;
                suffix = S_ISDIR(st.st_mode) ? "/" : "";
            }
            completion = g_strconcat(slash != NULL ? dir_part : "",
                                     ent->d_name, suffix, NULL);
            g_ptr_array_add(results, completion);
        }

        closedir(dir);
    }

    g_free(dir_part);
    g_free(file_part);
    g_free(expanded_dir);
}

/**
 * complete_c_types:
 *
 * Generates C type keyword completions.
 */
static void
complete_c_types(GPtrArray   *results,
                 const gchar *prefix)
{
    gsize prefix_len;
    guint i;

    prefix_len = strlen(prefix);

    for (i = 0; bacon_c_type_keywords[i] != NULL; i++)
        add_if_prefix(results, bacon_c_type_keywords[i], prefix, prefix_len);

    /* GObject type patterns */
    {
        static const gchar *gobject_types[] = {
            "GList", "GSList", "GHashTable", "GPtrArray", "GArray",
            "GByteArray", "GString", "GDateTime", "GError", "GVariant",
            "GMainLoop", "GMainContext", "GSource", "GIOChannel",
            "GObject", "GType", "GValue", "GClosure",
            "GInputStream", "GOutputStream", "GFile", "GCancellable",
            "GAsyncResult", "GTask", "GKeyFile", "GRegex", "GBytes",
            NULL
        };

        for (i = 0; gobject_types[i] != NULL; i++)
            add_if_prefix(results, gobject_types[i], prefix, prefix_len);
    }
}

/**
 * complete_c_funcs:
 *
 * Generates C function and keyword completions.
 */
static void
complete_c_funcs(GPtrArray   *results,
                 const gchar *prefix)
{
    gsize prefix_len;
    guint i;

    prefix_len = strlen(prefix);

    for (i = 0; glib_func_prefixes[i] != NULL; i++)
        add_if_prefix(results, glib_func_prefixes[i], prefix, prefix_len);

    for (i = 0; c_keywords[i] != NULL; i++)
        add_if_prefix(results, c_keywords[i], prefix, prefix_len);

    /* Also complete C types in function context */
    complete_c_types(results, prefix);
}

/**
 * complete_cdpath:
 *
 * Generates directory completions from $CDPATH for the cd command.
 * Supports both top-level names and nested paths (e.g., "bacon/src").
 * For nested paths, resolves the first component through CDPATH,
 * then completes subdirectories from the resolved path.
 */
static void
complete_cdpath(GPtrArray   *results,
                const gchar *prefix,
                BaconShell  *shell)
{
    BaconEnvironment *env;
    const gchar *cdpath;
    gchar **cdpath_dirs;
    gint i;
    const gchar *first_slash;
    gchar *first_component;
    const gchar *remainder;

    env = bacon_shell_get_environment(shell);
    cdpath = bacon_environment_get(env, "CDPATH");
    if (cdpath == NULL || cdpath[0] == '\0')
        return;

    cdpath_dirs = g_strsplit(cdpath, ":", -1);

    first_slash = strchr(prefix, '/');
    if (first_slash != NULL) {
        /*
         * Nested path: e.g. "bacon/src" or "bacon/src/co".
         * Resolve "bacon" through CDPATH, then complete within
         * the resolved directory.
         */
        const gchar *last_slash;
        gchar *dir_prefix;
        gchar *file_part;
        gsize file_part_len;

        first_component = g_strndup(prefix, (gsize)(first_slash - prefix));
        last_slash = strrchr(prefix, '/');
        dir_prefix = g_strndup(prefix, (gsize)(last_slash - prefix) + 1);
        file_part = g_strdup(last_slash + 1);
        file_part_len = strlen(file_part);
        remainder = first_slash + 1;

        for (i = 0; cdpath_dirs[i] != NULL; i++) {
            const gchar *search_dir;
            gchar *resolved;
            gchar *search_path;
            struct stat st;
            DIR *dir;

            search_dir = cdpath_dirs[i];
            if (search_dir[0] == '\0')
                search_dir = ".";

            resolved = g_build_filename(search_dir, first_component, NULL);
            if (stat(resolved, &st) != 0 || !S_ISDIR(st.st_mode)) {
                g_free(resolved);
                continue;
            }

            /* Build the full search path using the dir prefix after
             * the first component */
            if (strchr(remainder, '/') != NULL) {
                /* Multi-level: bacon/src/co → search bacon/src/ */
                gchar *sub;
                const gchar *sub_end;

                sub_end = strrchr(remainder, '/');
                sub = g_strndup(remainder, (gsize)(sub_end - remainder));
                search_path = g_build_filename(resolved, sub, NULL);
                g_free(sub);
            } else {
                search_path = g_strdup(resolved);
            }

            dir = opendir(search_path);
            if (dir != NULL) {
                struct dirent *ent;

                while ((ent = readdir(dir)) != NULL) {
                    struct stat est;
                    gchar *full;

                    if (ent->d_name[0] == '.' && file_part[0] != '.')
                        continue;
                    if (file_part_len > 0 &&
                        strncmp(ent->d_name, file_part, file_part_len) != 0)
                        continue;

                    full = g_build_filename(search_path, ent->d_name, NULL);
                    if (stat(full, &est) == 0 && S_ISDIR(est.st_mode)) {
                        gchar *completion;

                        completion = g_strconcat(dir_prefix, ent->d_name,
                                                  "/", NULL);
                        add_if_prefix(results, completion, prefix,
                                       strlen(prefix));
                        g_free(completion);
                    }
                    g_free(full);
                }
                closedir(dir);
            }

            g_free(search_path);
            g_free(resolved);
        }

        g_free(first_component);
        g_free(dir_prefix);
        g_free(file_part);
    } else {
        /*
         * Top-level: e.g. "bac" → search CDPATH dirs for "bac*"
         */
        gsize prefix_len;

        prefix_len = strlen(prefix);
        for (i = 0; cdpath_dirs[i] != NULL; i++) {
            DIR *dir;
            const gchar *search_dir;

            search_dir = cdpath_dirs[i];
            if (search_dir[0] == '\0')
                search_dir = ".";

            dir = opendir(search_dir);
            if (dir != NULL) {
                struct dirent *ent;

                while ((ent = readdir(dir)) != NULL) {
                    struct stat st;
                    gchar *full;

                    if (ent->d_name[0] == '.' && prefix[0] != '.')
                        continue;
                    if (prefix_len > 0 &&
                        strncmp(ent->d_name, prefix, prefix_len) != 0)
                        continue;

                    full = g_build_filename(search_dir, ent->d_name, NULL);
                    if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
                        gchar *completion;

                        completion = g_strconcat(ent->d_name, "/", NULL);
                        add_if_prefix(results, completion, prefix,
                                       prefix_len);
                        g_free(completion);
                    }
                    g_free(full);
                }
                closedir(dir);
            }
        }
    }

    g_strfreev(cdpath_dirs);
}

/**
 * complete_directories_only:
 *
 * Like complete_files but only completes directories (for cd).
 */
static void
complete_directories_only(GPtrArray   *results,
                          const gchar *prefix)
{
    gchar *dir_part;
    gchar *file_part;
    gchar *expanded_dir;
    const gchar *slash;
    DIR *dir;
    gsize file_part_len;

    slash = strrchr(prefix, '/');
    if (slash != NULL) {
        dir_part = g_strndup(prefix, (gsize)(slash - prefix) + 1);
        file_part = g_strdup(slash + 1);
    } else {
        dir_part = g_strdup(".");
        file_part = g_strdup(prefix);
    }

    /* Expand tilde */
    if (_gen_expand_tilde && dir_part[0] == '~') {
        const gchar *home;

        home = g_get_home_dir();
        if (home != NULL && (dir_part[1] == '\0' || dir_part[1] == '/'))
            expanded_dir = g_strconcat(home, dir_part + 1, NULL);
        else
            expanded_dir = g_strdup(dir_part);
    } else {
        expanded_dir = g_strdup(dir_part);
    }

    file_part_len = strlen(file_part);

    dir = opendir(expanded_dir);
    if (dir != NULL) {
        struct dirent *ent;

        while ((ent = readdir(dir)) != NULL) {
            struct stat st;
            gchar *full;

            if (ent->d_name[0] == '.' && file_part[0] != '.')
                continue;
            if (file_part_len > 0 &&
                strncmp(ent->d_name, file_part, file_part_len) != 0)
                continue;

            full = g_build_filename(expanded_dir, ent->d_name, NULL);
            if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
                gchar *completion;

                /*
                 * Match CDPATH's spelling before deduplication, or
                 * name and name/ leave a slashless common prefix.
                 */
                if (slash != NULL)
                    completion = g_strconcat(dir_part, ent->d_name, "/", NULL);
                else
                    completion = g_strconcat(ent->d_name, "/", NULL);
                g_ptr_array_add(results, completion);
            }
            g_free(full);
        }
        closedir(dir);
    }

    g_free(dir_part);
    g_free(file_part);
    g_free(expanded_dir);
}

/* ---- Bash programmable completion bridge ---- */

/**
 * split_comp_words:
 * @line: the full command line
 * @cursor_pos: byte offset of cursor
 * @out_cword: (out): index of word being completed
 *
 * Splits @line into words the same way bash does for COMP_WORDS,
 * respecting quoting.  Returns a NULL-terminated array of words.
 * The caller must free with g_strfreev().
 */
static gchar **
split_comp_words(const gchar *line,
                 guint        cursor_pos,
                 gint        *out_cword)
{
    GPtrArray *words;
    GString *cur;
    const gchar *p;
    gboolean in_sq = FALSE;
    gboolean in_dq = FALSE;
    guint pos = 0;

    words = g_ptr_array_new();
    cur = g_string_new(NULL);
    *out_cword = 0;

    for (p = line; *p != '\0'; p++, pos++) {
        if (pos == cursor_pos)
            *out_cword = (gint)words->len;

        if (*p == '\'' && !in_dq) {
            in_sq = !in_sq;
            g_string_append_c(cur, *p);
        } else if (*p == '"' && !in_sq) {
            in_dq = !in_dq;
            g_string_append_c(cur, *p);
        } else if (*p == '\\' && !in_sq && *(p + 1) != '\0') {
            g_string_append_c(cur, *p);
            p++; pos++;
            g_string_append_c(cur, *p);
        } else if ((*p == ' ' || *p == '\t') && !in_sq && !in_dq) {
            if (cur->len > 0) {
                g_ptr_array_add(words, g_string_free(cur, FALSE));
                cur = g_string_new(NULL);
            }
        } else {
            g_string_append_c(cur, *p);
        }
    }

    /* Cursor at end of line */
    if (pos == cursor_pos || cursor_pos >= pos)
        *out_cword = (gint)words->len;

    /* Add final word (may be empty if cursor is after a space) */
    g_ptr_array_add(words, g_string_free(cur, FALSE));
    g_ptr_array_add(words, NULL);

    return (gchar **)g_ptr_array_free(words, FALSE);
}

/**
 * complete_via_bash:
 * @results: array to append completions to
 * @line: the full command line
 * @cursor_pos: byte offset of cursor
 * @cmd_name: the command being completed for
 *
 * Shells out to bash to leverage its programmable completion system.
 * This gives us completions for ssh (hostnames), git (subcommands,
 * options, branches), and any other command with bash-completion
 * scripts installed.
 */
static void
complete_via_bash(GPtrArray   *results,
                  const gchar *line,
                  guint        cursor_pos,
                  const gchar *cmd_name)
{
    gchar **comp_words;
    gint comp_cword;
    GString *script;
    GString *words_str;
    const gchar *std_out;
    const gchar *candidate;
    gsize output_length;
    g_autoptr(GSubprocess) child = NULL;
    g_autoptr(GBytes) output = NULL;
    gchar *child_argv[4];
	g_autofree gchar *quoted_cmd = g_shell_quote(cmd_name);
    gint i;
    gboolean filenames;

    comp_words = split_comp_words(line, cursor_pos, &comp_cword);

    /* Build COMP_WORDS=(...) string */
    words_str = g_string_new("(");
    for (i = 0; comp_words[i] != NULL; i++) {
        g_autofree gchar *escaped = g_shell_quote(comp_words[i]);
        if (i > 0)
            g_string_append_c(words_str, ' ');
        g_string_append(words_str, escaped);
    }
    g_string_append_c(words_str, ')');

    /*
     * Build a bash script that:
     *  1. Sources bash-completion
     *  2. Loads the completion spec for the command
     *  3. Sets COMP_WORDS, COMP_CWORD, COMP_LINE, COMP_POINT
     *  4. Looks up and calls the registered completion function
     *  5. Prints filename/nospace metadata and NUL-delimited candidates
     */
    script = g_string_new(NULL);
    g_string_append(script,
        "source /usr/share/bash-completion/bash_completion 2>/dev/null || exit 1; ");
    g_string_append_printf(script,
		"_completion_loader %s 2>/dev/null; ", quoted_cmd);
    g_string_append_printf(script,
        "_spec=$(complete -p %s 2>/dev/null); ", quoted_cmd);
    g_string_append(script,
        "_func=$(printf '%s' \"$_spec\" | sed -n 's/.*-F \\([^ ]*\\).*/\\1/p'); "
        "[ -z \"$_func\" ] && exit 1; "
        "_bacon_filenames=0; _bacon_nospace=0; "
        "case \" $_spec \" in *' -o filenames '*) _bacon_filenames=1;; esac; "
        "case \" $_spec \" in *' -o nospace '*) _bacon_nospace=1;; esac; "
        /* compopt normally fails outside interactive completion. Capture
         * the two insertion options that providers change dynamically. */
        "compopt() { local mode arg; mode=-o; for arg; do "
        "case $arg in -o|+o) mode=$arg;; "
        "filenames) if [[ $mode == -o ]]; then _bacon_filenames=1; else _bacon_filenames=0; fi;; "
        "nospace) if [[ $mode == -o ]]; then _bacon_nospace=1; else _bacon_nospace=0; fi;; "
        "esac; done; return 0; }; ");
    {
        g_autofree gchar *quoted_line = g_shell_quote(line);
        g_autofree gchar *quoted_cur = NULL;
        g_autofree gchar *quoted_prev = NULL;

        g_string_append_printf(script,
            "COMP_LINE=%s; ", quoted_line);
        g_string_append_printf(script,
            "COMP_POINT=%u; ", cursor_pos);
        g_string_append_printf(script,
            "COMP_WORDS=%s; ", words_str->str);
        g_string_append_printf(script,
            "COMP_CWORD=%d; ", comp_cword);

        quoted_cur = g_shell_quote(
            comp_words[comp_cword] != NULL
                ? comp_words[comp_cword] : "");
        quoted_prev = g_shell_quote(
            (comp_cword > 0 && comp_words[comp_cword - 1] != NULL)
                ? comp_words[comp_cword - 1] : "");

        g_string_append_printf(script,
            "\"$_func\" %s %s %s 2>/dev/null; ",
			quoted_cmd, quoted_cur, quoted_prev);
    }
    g_string_append(script,
        "printf 'BACON:%s:%s\\0' \"$_bacon_filenames\" \"$_bacon_nospace\"; "
        "printf '%s\\0' \"${COMPREPLY[@]}\"");

    g_string_free(words_str, TRUE);
    g_strfreev(comp_words);

    child_argv[0] = (gchar *)"bash";
    child_argv[1] = (gchar *)"-c";
    child_argv[2] = script->str;
    child_argv[3] = NULL;

    child = g_subprocess_newv((const gchar * const *)child_argv,
                             G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                             G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL);
    g_string_free(script, TRUE);
    if (child == NULL ||
        !g_subprocess_communicate(child, NULL, NULL, &output, NULL, NULL) ||
        !g_subprocess_get_successful(child))
        return;

    /* Read binary output with a length: filenames may contain newlines. */
    std_out = g_bytes_get_data(output, &output_length);
    if (output_length < 10 || memcmp(std_out, "BACON:", 6) != 0 ||
        (std_out[6] != '0' && std_out[6] != '1') || std_out[7] != ':' ||
        (std_out[8] != '0' && std_out[8] != '1') || std_out[9] != '\0')
        return;
    filenames = std_out[6] == '1';
    _gen_bash_nospace = std_out[8] == '1';
    for (candidate = std_out + 10; candidate < std_out + output_length;
         candidate += strlen(candidate) + 1) {
        if (memchr(candidate, '\0', std_out + output_length - candidate) == NULL)
            break;
        if (*candidate == '\0')
            continue;
        if (filenames && !g_str_has_suffix(candidate, "/") &&
            g_file_test(candidate, G_FILE_TEST_IS_DIR)) {
            g_autofree gchar *directory = g_strconcat(candidate, "/", NULL);

            add_if_prefix(results, directory, "", 0);
        } else {
            add_if_prefix(results, candidate, "", 0);
        }
    }
    if (results->len > 0)
        _gen_source = filenames ? COMPLETE_SOURCE_BASH_FILES : COMPLETE_SOURCE_BASH;
}

/**
 * get_command_name:
 *
 * Extracts the command name (first word) from the line.
 * Returns a newly-allocated string, or NULL.
 */
static gchar *
get_command_name(const gchar *line)
{
    const gchar *p;
    const gchar *start;
    gchar quote = 0;
    g_autofree gchar *raw = NULL;

    p = line;
    while (*p == ' ' || *p == '\t') p++;
    start = p;
    while (*p != '\0') {
        if (*p == '\\' && quote != '\'' && p[1] != '\0') {
            p += 2;
            continue;
        }
        if (quote != 0) {
            if (*p == quote)
                quote = 0;
        } else if (*p == '\'' || *p == '\"') {
            quote = *p;
        } else if (g_ascii_isspace(*p)) {
            break;
        }
        p++;
    }
    if (p == start)
        return NULL;
    raw = g_strndup(start, (gsize)(p - start));
    return completion_dequote(raw, 0);
}

/* ---- Public API: generate completions ---- */

static gint
str_compare(gconstpointer a,
            gconstpointer b)
{
    return g_strcmp0(*(const gchar **)a, *(const gchar **)b);
}

GPtrArray *
bacon_tab_complete_generate(const gchar *line,
                            guint        cursor_pos,
                            BaconShell  *shell)
{
    GPtrArray *results;
    BaconCompleteContext ctx;
    guint word_start;
    gchar *prefix;
    BaconModuleManager *mm;
	guint command_start;
	g_autofree gchar *command_line = NULL;

    g_return_val_if_fail(line != NULL, NULL);
    g_return_val_if_fail(BACON_IS_SHELL(shell), NULL);

	cursor_pos = MIN(cursor_pos, strlen(line));
	command_start = completion_command_start(line, cursor_pos);
	command_line = g_strndup(line + command_start, cursor_pos - command_start);

    results = g_ptr_array_new_with_free_func(g_free);
    _gen_source = COMPLETE_SOURCE_NONE;

    ctx = bacon_tab_complete_detect_context(line, cursor_pos, &word_start);
    {
        g_autofree gchar *raw = g_strndup(line + word_start, cursor_pos - word_start);

        prefix = completion_dequote(raw, 0);
    }

    _gen_expand_tilde = line[word_start] == '~';

    switch (ctx) {
    case BACON_COMPLETE_COMMAND:
        _gen_source = COMPLETE_SOURCE_COMMANDS;
        complete_commands(results, prefix, shell);
        /* Bacon is a hybrid shell — C functions are valid at command position */
        complete_c_funcs(results, prefix);
        /* Also complete files if prefix contains / or ~ */
        if (strchr(prefix, '/') != NULL || prefix[0] == '~' ||
            prefix[0] == '.')
        {
            complete_files(results, prefix, TRUE);
            _gen_source = COMPLETE_SOURCE_FILES;
        }
        break;

    case BACON_COMPLETE_ARGUMENT:
        {
            gchar *cmd_name;

			cmd_name = get_command_name(command_line);
            if (cmd_name != NULL && g_strcmp0(cmd_name, "cd") == 0) {
                /* cd: only complete directories + search CDPATH */
                complete_directories_only(results, prefix);
                /* Match cd's exclusion of absolute, tilde and dot paths. */
                if (prefix[0] != '/' && prefix[0] != '~' && prefix[0] != '.')
                    complete_cdpath(results, prefix, shell);
                _gen_source = COMPLETE_SOURCE_FILES;
            } else {
                /*
                 * Try bash's programmable completion first —
                 * this gives us ssh hostname completion, git
                 * subcommand/option/branch completion, etc.
                 */
                if (cmd_name != NULL)
					complete_via_bash(results, command_line, cursor_pos - command_start,
                                     cmd_name);

                if (results->len == 0) {
                    /*
                     * Fall back to file completion only when bash's
                     * programmable completion didn't produce results.
                     * Commands with registered completions handle
                     * file arguments themselves (e.g. git add).
                     */
                    complete_files(results, prefix, FALSE);
                    _gen_source = COMPLETE_SOURCE_FILES;
                }
            }
            g_free(cmd_name);
        }
        break;

    case BACON_COMPLETE_VARIABLE:
        complete_variables(results, prefix, shell);
        break;

    case BACON_COMPLETE_C_TYPE:
        complete_c_types(results, prefix);
        break;

    case BACON_COMPLETE_C_FUNC:
        complete_c_funcs(results, prefix);
        /* Also complete files for #include etc. */
        if (strchr(prefix, '/') != NULL || prefix[0] == '.') {
            complete_files(results, prefix, FALSE);
            _gen_source = COMPLETE_SOURCE_FILES;
        }
        break;
    }

    /* Ask modules for additional completions */
    mm = bacon_shell_get_module_manager(shell);
    if (mm != NULL) {
        GPtrArray *module_completions;

        module_completions = bacon_module_manager_dispatch_completion(
                                mm, line, cursor_pos);
        if (module_completions != NULL) {
            guint i;

            for (i = 0; i < module_completions->len; i++) {
                const gchar *mc;

                mc = g_ptr_array_index(module_completions, i);
                add_if_prefix(results, mc, prefix, strlen(prefix));
            }
            g_ptr_array_unref(module_completions);
        }
    }

    g_free(prefix);

    if (results->len == 0) {
        g_ptr_array_unref(results);
        return NULL;
    }

    /* Sort results alphabetically */
    g_ptr_array_sort(results, str_compare);

    return results;
}

/* ---- Readline integration ---- */

static gint _gen_index;
static GPtrArray *_gen_results;
static guint _gen_replacement_start;

/**
 * readline_generator:
 *
 * Readline generator function called repeatedly with state=0 for
 * the first call, state!=0 for subsequent calls.
 */
static char *
readline_generator(const char *text,
                   int         state)
{
    (void)text;

    if (state == 0) {
        /* First call — generate completions */
        if (_gen_results != NULL) {
            g_ptr_array_unref(_gen_results);
            _gen_results = NULL;
        }

        _gen_index = 0;
        _gen_results = bacon_tab_complete_generate(
                           rl_line_buffer,
                           (guint)rl_point,
                           _complete_shell);

        /*
         * Set space-append behavior based on completion source.
         * These are checked by readline AFTER rl_completion_matches
         * returns, so setting them here (inside the generator's
         * first call) is fine.
         */
        switch (_gen_source) {
        case COMPLETE_SOURCE_FILES:
            /*
             * Quote filenames, but do not ask Readline to stat the quoted
             * spelling or append another directory slash. Candidates already
             * include suffixes, including directories resolved via CDPATH.
             */
            rl_filename_completion_desired = 0;
            BACON_RL_SET_FULL_QUOTING(1);
            rl_completion_suppress_append = 1;
            break;

        case COMPLETE_SOURCE_BASH_FILES:
            rl_filename_completion_desired = 0;
            BACON_RL_SET_FULL_QUOTING(1);
            rl_completion_suppress_append = _gen_bash_nospace ||
                (_gen_results != NULL && _gen_results->len == 1 &&
                 g_str_has_suffix(g_ptr_array_index(_gen_results, 0), "/"));
            break;

        case COMPLETE_SOURCE_BASH:
            /*
             * Respect the provider's nospace setting and avoid doubling
             * spaces already supplied by providers such as Git.
             */
            rl_filename_completion_desired = 0;
            rl_completion_suppress_append = _gen_bash_nospace;
            if (_gen_results != NULL && _gen_results->len == 1) {
                const gchar *candidate = g_ptr_array_index(_gen_results, 0);
                gsize length = strlen(candidate);

                if (length > 0 && g_ascii_isspace(candidate[length - 1]))
                    rl_completion_suppress_append = 1;
            }
            break;

        case COMPLETE_SOURCE_COMMANDS:
            rl_filename_completion_desired = 0;
            BACON_RL_SET_FULL_QUOTING(1);
            rl_completion_suppress_append = 0;
            break;

        case COMPLETE_SOURCE_NONE:
            /*
             * Commands, variables, keywords: readline appends
             * a space after the completed word.
             */
            rl_filename_completion_desired = 0;
            rl_completion_suppress_append = 0;
            break;
        }
    }

    if (_gen_results == NULL ||
        _gen_index >= (gint)_gen_results->len)
        return NULL;

    /* Readline takes ownership of the returned string (must be malloc'd) */
    {
        const gchar *candidate = g_ptr_array_index(_gen_results, _gen_index++);
        guint word_start;
        g_autofree gchar *word = extract_word(rl_line_buffer, rl_point, &word_start);

        /* Readline replaces from the last opening quote.  Keep any literal
         * prefix before it (en'try s), rather than inserting it twice. */
        if ((_gen_source == COMPLETE_SOURCE_FILES || _gen_source == COMPLETE_SOURCE_BASH_FILES ||
             _gen_source == COMPLETE_SOURCE_COMMANDS) &&
            _gen_replacement_start > word_start) {
            g_autofree gchar *raw = g_strndup(rl_line_buffer + word_start,
                                             _gen_replacement_start - word_start);
            g_autofree gchar *prefix = completion_dequote(raw, 0);

            if (g_str_has_prefix(candidate, prefix))
                candidate += strlen(prefix);
        }
        return strdup(candidate);
    }
}

/**
 * readline_completion:
 *
 * rl_attempted_completion_function callback.  Returns an array of
 * matches or NULL to fall through to default filename completion.
 */
static char **
readline_completion(const char *text,
                    int         start,
                    int         end)
{
    _gen_replacement_start = start;
    (void)end;

    /* Suppress default filename completion when our generator returns NULL */
    rl_attempted_completion_over = 1;

    return rl_completion_matches(text, readline_generator);
}

/* ---- Reset ---- */

void
bacon_tab_complete_reset(void)
{
    if (_gen_results != NULL) {
        g_ptr_array_unref(_gen_results);
        _gen_results = NULL;
    }
    _gen_index = 0;
    _gen_source = COMPLETE_SOURCE_NONE;
}

/* ---- Init ---- */

void
bacon_tab_complete_init(BaconShell *shell)
{
    g_return_if_fail(BACON_IS_SHELL(shell));

    bacon_tab_complete_reset();
    _complete_shell = shell;

    /* Install readline hooks */
    rl_attempted_completion_function = readline_completion;

    /*
     * Set word break characters.  We include shell operators so
     * readline sees words the same way we do.
     */
    rl_completer_word_break_characters =
        " \t\n|&;()<>";

    rl_completer_quote_characters = "\"'";
    rl_filename_quote_characters = " \t\n\r\\\"'`$&;|<>(){}[]*?!#~";
    rl_filename_quoting_function = completion_quote;
    rl_filename_dequoting_function = completion_dequote;
    rl_char_is_quoted_p = completion_char_is_quoted;

    /* rl_completion_suppress_append is set dynamically in readline_completion() */
}

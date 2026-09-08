/*
 * bacon-c-detect.c - C/shell discrimination heuristics
 *
 * Copyright (C) 2026  Zach Podbielniak
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#define BACON_COMPILATION
#include "bacon-c-detect.h"

#include <string.h>

/* ---- C type keyword detection ---- */

const gchar *bacon_c_type_keywords[] = {
    "int", "char", "short", "long", "float", "double", "void",
    "unsigned", "signed", "const", "static", "volatile",
    "register", "extern", "struct", "union", "enum", "typedef",
    "gchar", "gint", "guint", "gboolean", "gdouble", "gfloat",
    "glong", "gulong", "gsize", "gssize", "gpointer",
    "gconstpointer", "gint8", "guint8", "gint16", "guint16",
    "gint32", "guint32", "gint64", "guint64",
    "size_t", "ssize_t", "off_t", "pid_t", "uid_t", "gid_t",
    "FILE",
    NULL
};

/**
 * bacon_c_detect_is_type_start:
 * @text: the input line
 *
 * Checks if the line starts with a C type keyword or GObject type
 * pattern (G followed by uppercase letter).
 *
 * Returns: %TRUE if the line looks like a C declaration
 */
gboolean
bacon_c_detect_is_type_start(const gchar *text)
{
    const gchar *p;
    guint i;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* GObject types: G followed by uppercase (GList, GString, etc.) */
    if (p[0] == 'G' && g_ascii_isupper(p[1])) {
        /* Make sure it's not a shell command -- need space or * after type */
        const gchar *s = p + 2;
        while (g_ascii_isalnum(*s) || *s == '_')
            s++;
        if (*s == ' ' || *s == '\t' || *s == '*')
            return TRUE;
    }

    /* Check against known C type keywords */
    for (i = 0; bacon_c_type_keywords[i] != NULL; i++) {
        gsize len;

        len = strlen(bacon_c_type_keywords[i]);
        if (strncmp(p, bacon_c_type_keywords[i], len) == 0 &&
            !g_ascii_isalnum(p[len]) && p[len] != '_')
        {
            return TRUE;
        }
    }

    return FALSE;
}

/**
 * bacon_c_detect_is_declaration:
 * @text: the (expanded) input line
 * @c_code: (out): the C code portion (caller must free)
 * @rest: (out) (nullable): the rest of the pipeline after |
 *
 * Checks if the line starts with a C type keyword and extracts
 * the C code portion (preserving semicolons as C, not shell
 * separators).  Splits at the first top-level | for piping.
 *
 * Returns: %TRUE if it looks like a C declaration line
 */
gboolean
bacon_c_detect_is_declaration(const gchar *text, gchar **c_code, gchar **rest)
{
    const gchar *scan;
    int paren_depth;
    int brace_depth;
    gboolean in_dquote;
    gboolean in_squote;

    if (!bacon_c_detect_is_type_start(text))
        return FALSE;

    /* Find the first top-level | to split C code from pipeline rest */
    scan = text;
    paren_depth = 0;
    brace_depth = 0;
    in_dquote = FALSE;
    in_squote = FALSE;

    while (*scan != '\0') {
        if (!in_squote && *scan == '\\' && *(scan + 1) != '\0') {
            scan += 2;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '\'') {
            in_squote = TRUE;
            scan++;
            continue;
        }
        if (in_squote && *scan == '\'') {
            in_squote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '"') {
            in_dquote = TRUE;
            scan++;
            continue;
        }
        if (in_dquote && *scan == '"') {
            in_dquote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote) {
            if (*scan == '(')
                paren_depth++;
            else if (*scan == ')')
                paren_depth--;
            else if (*scan == '{')
                brace_depth++;
            else if (*scan == '}')
                brace_depth--;
            else if (*scan == '|' && paren_depth == 0 &&
                     brace_depth == 0 && *(scan + 1) != '|') {
                *c_code = g_strstrip(g_strndup(text,
                                     (gsize)(scan - text)));
                *rest = g_strstrip(g_strdup(scan + 1));
                return TRUE;
            }
        }
        scan++;
    }

    /* No pipe -- entire line is C code */
    *c_code = g_strstrip(g_strdup(text));
    *rest = NULL;
    return TRUE;
}

/**
 * bacon_c_detect_is_expression:
 * @text: the (expanded) input line
 * @c_expr: (out): the C expression portion (caller must free)
 * @rest: (out) (nullable): the rest of the pipeline after |
 *
 * Checks if the input looks like a C function call expression.
 * The heuristic: starts with an identifier immediately followed by '('.
 *
 * Returns: %TRUE if it looks like a C expression
 */
gboolean
bacon_c_detect_is_expression(const gchar *text, gchar **c_expr, gchar **rest)
{
    const gchar *p;
    const gchar *id_start;
    gchar *word;
    gboolean is_keyword;
    const gchar *scan;
    int paren_depth;
    gboolean in_dquote;
    gboolean in_squote;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Must start with identifier character */
    if (!g_ascii_isalpha(*p) && *p != '_')
        return FALSE;

    id_start = p;
    while (g_ascii_isalnum(*p) || *p == '_')
        p++;

    /* Must be immediately followed by ( */
    if (*p != '(')
        return FALSE;

    /* Reject shell keywords */
    word = g_strndup(id_start, (gsize)(p - id_start));
    is_keyword = (g_strcmp0(word, "if") == 0 ||
                  g_strcmp0(word, "then") == 0 ||
                  g_strcmp0(word, "else") == 0 ||
                  g_strcmp0(word, "elif") == 0 ||
                  g_strcmp0(word, "fi") == 0 ||
                  g_strcmp0(word, "while") == 0 ||
                  g_strcmp0(word, "do") == 0 ||
                  g_strcmp0(word, "done") == 0 ||
                  g_strcmp0(word, "for") == 0 ||
                  g_strcmp0(word, "case") == 0 ||
                  g_strcmp0(word, "esac") == 0 ||
                  g_strcmp0(word, "until") == 0 ||
                  g_strcmp0(word, "function") == 0 ||
                  g_strcmp0(word, "test") == 0);
    g_free(word);

    if (is_keyword)
        return FALSE;

    /* Verify there is a matching close paren somewhere */
    {
        const gchar *check;
        int depth;

        check = p + 1;
        depth = 1;

        while (*check != '\0' && depth > 0) {
            if (*check == '(')
                depth++;
            else if (*check == ')')
                depth--;
            else if (*check == '"') {
                check++;
                while (*check != '\0' && *check != '"') {
                    if (*check == '\\' && *(check + 1) != '\0')
                        check++;
                    check++;
                }
            } else if (*check == '\'') {
                check++;
                while (*check != '\0' && *check != '\'')
                    check++;
            }
            if (depth > 0 && *check != '\0')
                check++;
        }

        if (depth != 0)
            return FALSE;
    }

    /*
     * Find the first top-level | (not inside parens or quotes)
     * to split the C expression from the rest of the pipeline.
     */
    scan = text;
    paren_depth = 0;
    in_dquote = FALSE;
    in_squote = FALSE;

    while (*scan != '\0') {
        if (!in_squote && *scan == '\\' && *(scan + 1) != '\0') {
            scan += 2;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '\'') {
            in_squote = TRUE;
            scan++;
            continue;
        }
        if (in_squote && *scan == '\'') {
            in_squote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote && *scan == '"') {
            in_dquote = TRUE;
            scan++;
            continue;
        }
        if (in_dquote && *scan == '"') {
            in_dquote = FALSE;
            scan++;
            continue;
        }
        if (!in_squote && !in_dquote) {
            if (*scan == '(')
                paren_depth++;
            else if (*scan == ')')
                paren_depth--;
            else if (*scan == '|' && paren_depth == 0 &&
                     *(scan + 1) != '|') {
                /* Found top-level pipe */
                *c_expr = g_strstrip(g_strndup(text, (gsize)(scan - text)));
                *rest = g_strstrip(g_strdup(scan + 1));
                return TRUE;
            }
        }
        scan++;
    }

    /* No pipe -- entire thing is C expression */
    *c_expr = g_strstrip(g_strdup(text));
    *rest = NULL;
    return TRUE;
}

/**
 * bacon_c_detect_is_block_start:
 *
 * Returns %TRUE if the (stripped) line is a bare opening brace.
 */
gboolean
bacon_c_detect_is_block_start(const gchar *line)
{
    const gchar *p;

    p = line;
    while (*p == ' ' || *p == '\t')
        p++;

    return (*p == '{' &&
            (p[1] == '\0' || p[1] == ' ' || p[1] == '\t' ||
             p[1] == '\n'));
}

/**
 * bacon_c_detect_looks_like_c:
 * @text: the input line
 *
 * Quick check: returns %TRUE if a line looks like C code
 * (type declaration, function call, or block start).
 */
gboolean
bacon_c_detect_looks_like_c(const gchar *text)
{
    const gchar *p;
    const gchar *id_end;
    gchar *word;
    gboolean is_keyword;

    p = text;
    while (*p == ' ' || *p == '\t')
        p++;

    /* Block start or end */
    if (*p == '{' || *p == '}')
        return TRUE;

    /* return statement */
    if (strncmp(p, "return ", 7) == 0 || strncmp(p, "return;", 7) == 0)
        return TRUE;

    /* C else keyword (else, else {, else if) */
    if (strncmp(p, "else", 4) == 0 &&
        (p[4] == '\0' || p[4] == ' ' || p[4] == '\t' || p[4] == '{'))
        return TRUE;

    /* C do keyword (do { ... } while) */
    if (strncmp(p, "do", 2) == 0 &&
        (p[2] == '\0' || p[2] == ' ' || p[2] == '\t' || p[2] == '{'))
        return TRUE;

    /* Type keyword -> declaration */
    if (bacon_c_detect_is_type_start(text))
        return TRUE;

    /* identifier-based checks */
    if (g_ascii_isalpha(*p) || *p == '_') {
        id_end = p;
        while (g_ascii_isalnum(*id_end) || *id_end == '_')
            id_end++;

        /* identifier( -> C function call (exclude shell keywords) */
        if (*id_end == '(') {
            word = g_strndup(p, (gsize)(id_end - p));
            is_keyword = (g_strcmp0(word, "if") == 0 ||
                          g_strcmp0(word, "then") == 0 ||
                          g_strcmp0(word, "else") == 0 ||
                          g_strcmp0(word, "elif") == 0 ||
                          g_strcmp0(word, "fi") == 0 ||
                          g_strcmp0(word, "while") == 0 ||
                          g_strcmp0(word, "do") == 0 ||
                          g_strcmp0(word, "done") == 0 ||
                          g_strcmp0(word, "for") == 0 ||
                          g_strcmp0(word, "case") == 0 ||
                          g_strcmp0(word, "esac") == 0 ||
                          g_strcmp0(word, "until") == 0 ||
                          g_strcmp0(word, "function") == 0 ||
                          g_strcmp0(word, "test") == 0);
            g_free(word);
			if (!is_keyword) {
				const gchar *tail = id_end + 1;

				/* An empty parameter list followed by a shell body is
				 * a function definition, not a C function call. */
				while (g_ascii_isspace(*tail))
					tail++;
				if (*tail == ')') {
					tail++;
					while (g_ascii_isspace(*tail))
						tail++;
					if (*tail == '{')
						return FALSE;
				}
                return TRUE;
			}
        }

        /*
         * C control flow: for/while/if/switch followed by space then (
         * Shell uses different syntax (for x in, while cmd; do, if cmd; then)
         * so keyword + ( is reliably C.
         */
        {
            const gchar *after = id_end;

            while (*after == ' ' || *after == '\t')
                after++;
            if (*after == '(') {
                word = g_strndup(p, (gsize)(id_end - p));
                if (g_strcmp0(word, "for") == 0 ||
                    g_strcmp0(word, "while") == 0 ||
                    g_strcmp0(word, "if") == 0 ||
                    g_strcmp0(word, "switch") == 0 ||
                    g_strcmp0(word, "else") == 0)
                {
                    g_free(word);
                    return TRUE;
                }
                g_free(word);
            }
        }

        /*
         * User-defined type declaration: UpperCase [*]ident
         * Catches: Point p = ..., MyStruct *ptr, GValue val;
         * Requires first identifier to start uppercase to avoid
         * false positives with shell commands (echo, ls, etc.).
         */
        if (g_ascii_isupper(*p)) {
            const gchar *q = id_end;
            gboolean has_ptr = FALSE;

            while (*q == ' ' || *q == '\t')
                q++;

            /* Pointer stars */
            if (*q == '*') {
                has_ptr = TRUE;
                while (*q == '*' || *q == ' ' || *q == '\t')
                    q++;
            }

            /* Must be followed by another identifier */
            if (g_ascii_isalpha(*q) || *q == '_') {
                if (has_ptr)
                    return TRUE;  /* Type *var -- pointer declaration */

                /* Type var -- check for = [ ; , to confirm */
                {
                    const gchar *r = q;

                    while (g_ascii_isalnum(*r) || *r == '_')
                        r++;
                    while (*r == ' ' || *r == '\t')
                        r++;
                    if (*r == '=' || *r == '[' || *r == ';' ||
                        *r == ',' || *r == '{')
                        return TRUE;
                }
            }
        }

        /*
         * C assignment: ident = expr (space before =, unlike shell FOO=bar)
         * Also catches: ident += -= *= /= etc., ident++ ident--
         * And: ident[expr] = ..., ident.field = ..., ident->field = ...
         */
        {
            const gchar *q = id_end;

            /* Skip array subscript or member access */
            while (*q == '[' || *q == '.' ||
                   (*q == '-' && q[1] == '>')) {
                if (*q == '[') {
                    while (*q != '\0' && *q != ']') q++;
                    if (*q == ']') q++;
                } else if (*q == '-' && q[1] == '>') {
                    q += 2;
                    while (g_ascii_isalnum(*q) || *q == '_') q++;
                } else {
                    q++;
                    while (g_ascii_isalnum(*q) || *q == '_') q++;
                }
            }

            /* Need space before operator to distinguish from shell FOO=bar */
            if (*q == ' ' || *q == '\t') {
                while (*q == ' ' || *q == '\t')
                    q++;

				/* Whitespace followed by ++/-- is a shell argument.
				 * In particular, -- ends option processing; it must
				 * never send an external command to GCC. Use compact
				 * counter++/counter-- in the hybrid C REPL. */

                /* ident = expr  (space before =, not ==) */
                if (*q == '=' && q[1] != '=')
                    return TRUE;

                /* ident += -= *= /= %= etc. */
                if ((*q == '+' || *q == '-' || *q == '*' ||
                     *q == '/' || *q == '%' || *q == '&' ||
                     *q == '|' || *q == '^') && q[1] == '=')
                    return TRUE;
            }
        }
    }

    return FALSE;
}

/**
 * bacon_c_detect_count_braces:
 *
 * Adjusts @depth by counting { and } in @line, respecting
 * string and character literals.
 */
void
bacon_c_detect_count_braces(const gchar *line, int *depth)
{
    const gchar *s;

    for (s = line; *s != '\0'; s++) {
        if (*s == '"') {
            s++;
            while (*s != '\0' && *s != '"') {
                if (*s == '\\' && *(s + 1) != '\0')
                    s++;
                s++;
            }
            if (*s == '\0') break;
        } else if (*s == '\'') {
            s++;
            while (*s != '\0' && *s != '\'') {
                if (*s == '\\' && *(s + 1) != '\0')
                    s++;
                s++;
            }
            if (*s == '\0') break;
        } else if (*s == '{') {
            (*depth)++;
        } else if (*s == '}') {
            (*depth)--;
        }
    }
}

/**
 * bacon_c_detect_is_file_scope:
 *
 * Returns %TRUE if a C line should be placed at file scope
 * (before main) rather than inside main.  This includes:
 * - preprocessor directives (#include, #define, etc.)
 * - typedef declarations
 * - struct/union/enum definitions (with { body })
 * - function definitions and forward declarations
 */
gboolean
bacon_c_detect_is_file_scope(const gchar *line)
{
    const gchar *p;
    int paren_depth;

    p = line;
    while (*p == ' ' || *p == '\t')
        p++;

    /* C control flow keywords are never file-scope items */
    {
        static const gchar *ctrl[] = {
            "if", "else", "while", "for", "do", "switch",
            "return", "goto", "break", "continue", "case",
            "default", NULL
        };
        guint ci;

        for (ci = 0; ctrl[ci] != NULL; ci++) {
            gsize cl = strlen(ctrl[ci]);

            if (strncmp(p, ctrl[ci], cl) == 0 &&
                !g_ascii_isalnum(p[cl]) && p[cl] != '_')
                return FALSE;
        }
    }

    /* Preprocessor directives */
    if (*p == '#')
        return TRUE;

    /* typedef always goes to file scope */
    if (strncmp(p, "typedef", 7) == 0 &&
        !g_ascii_isalnum(p[7]) && p[7] != '_')
        return TRUE;

    /* struct/union/enum: file scope only if followed by name then { */
    if ((strncmp(p, "struct", 6) == 0 &&
         !g_ascii_isalnum(p[6]) && p[6] != '_') ||
        (strncmp(p, "union", 5) == 0 &&
         !g_ascii_isalnum(p[5]) && p[5] != '_') ||
        (strncmp(p, "enum", 4) == 0 &&
         !g_ascii_isalnum(p[4]) && p[4] != '_'))
    {
        const gchar *s = p;

        /* Skip keyword */
        while (g_ascii_isalpha(*s)) s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Skip optional name */
        if (g_ascii_isalpha(*s) || *s == '_') {
            while (g_ascii_isalnum(*s) || *s == '_') s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* If next is {, it's a type definition -> file scope */
        if (*s == '{')
            return TRUE;

        /* Otherwise it's a variable: struct Foo x = ... -> main body */
        return FALSE;
    }

    /*
     * Function definition detection:
     * [static|extern|inline|const|volatile] TYPE [*...] NAME ( ... ) [{;]
     *
     * We skip qualifiers and type, find the name, check for (params),
     * then check for { or ; after the closing ).
     */
    {
        const gchar *s = p;

        /* Skip storage-class and qualifier keywords */
        while (1) {
            gboolean matched = FALSE;
            static const gchar *quals[] = {
                "static", "extern", "inline", "const", "volatile", NULL
            };
            guint i;

            for (i = 0; quals[i] != NULL; i++) {
                gsize len = strlen(quals[i]);

                if (strncmp(s, quals[i], len) == 0 &&
                    !g_ascii_isalnum(s[len]) && s[len] != '_')
                {
                    s += len;
                    while (*s == ' ' || *s == '\t') s++;
                    matched = TRUE;
                    break;
                }
            }
            if (!matched)
                break;
        }

        /* Must start with a type identifier */
        if (!g_ascii_isalpha(*s) && *s != '_')
            return FALSE;

        /* Skip compound type: struct/union/enum + name */
        if (strncmp(s, "struct", 6) == 0 ||
            strncmp(s, "union", 5) == 0 ||
            strncmp(s, "enum", 4) == 0)
        {
            while (g_ascii_isalpha(*s)) s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* Skip type name (int, gchar, GList, unsigned long, etc.) */
        if (strncmp(s, "unsigned", 8) == 0 ||
            strncmp(s, "signed", 6) == 0)
        {
            while (g_ascii_isalpha(*s)) s++;
            while (*s == ' ' || *s == '\t') s++;
        }
        while (g_ascii_isalnum(*s) || *s == '_') s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Skip pointer stars */
        while (*s == '*') {
            s++;
            while (*s == ' ' || *s == '\t') s++;
        }

        /* Now should be at function/variable name */
        if (!g_ascii_isalpha(*s) && *s != '_')
            return FALSE;

        /* Skip name */
        while (g_ascii_isalnum(*s) || *s == '_') s++;
        while (*s == ' ' || *s == '\t') s++;

        /* Function: must have ( after name */
        if (*s != '(')
            return FALSE;

        /* Find matching ) */
        paren_depth = 1;
        s++;
        while (*s != '\0' && paren_depth > 0) {
            if (*s == '(') paren_depth++;
            else if (*s == ')') paren_depth--;
            s++;
        }
        if (paren_depth != 0)
            return FALSE;

        while (*s == ' ' || *s == '\t') s++;

        /* After ): { = body, ; = forward decl, EOL = body on next line */
        if (*s == '{' || *s == ';' || *s == '\0')
            return TRUE;
    }

    return FALSE;
}

/**
 * bacon_c_detect_partition_code:
 * @code: accumulated C code from multiple lines
 * @file_scope: (out): receives struct/function/typedef definitions
 * @main_body: (out): receives executable statements for main()
 *
 * Splits accumulated C code into file-scope definitions (placed
 * before main) and main-body statements (placed inside main).
 */
void
bacon_c_detect_partition_code(const gchar *code, GString *file_scope,
                              GString *main_body)
{
    gchar **lines;
    gchar **p;
    gboolean in_file_block;
    int depth;

    lines = g_strsplit(code, "\n", -1);
    in_file_block = FALSE;
    depth = 0;

    for (p = lines; *p != NULL; p++) {
        const gchar *stripped;

        stripped = *p;
        while (*stripped == ' ' || *stripped == '\t')
            stripped++;

        /* Inside a file-scope multi-line block (struct body, func body) */
        if (in_file_block) {
            g_string_append(file_scope, *p);
            g_string_append_c(file_scope, '\n');
            bacon_c_detect_count_braces(stripped, &depth);
            if (depth <= 0) {
                in_file_block = FALSE;
                depth = 0;
            }
            continue;
        }

        if (stripped[0] == '\0')
            continue;

        if (bacon_c_detect_is_file_scope(stripped)) {
            g_string_append(file_scope, *p);
            g_string_append_c(file_scope, '\n');

            /* Check if this starts a multi-line block */
            depth = 0;
            bacon_c_detect_count_braces(stripped, &depth);
            if (depth > 0)
                in_file_block = TRUE;
        } else {
            gsize slen = strlen(stripped);

            g_string_append(main_body, "    ");
            g_string_append(main_body, stripped);

            /*
             * Auto-append semicolon to C statements that need it.
             * Skip lines ending with ; { } , or \ (already terminated
             * or continuing).  Also skip C control flow lines like
             * if(...), for(...), while(...), else, do -- these are
             * followed by a body statement, not a semicolon.
             */
            if (slen > 0) {
                char last = stripped[slen - 1];

                if (last != ';' && last != '{' && last != '}' &&
                    last != ',' && last != '\\' && last != ':')
                {
                    gboolean is_ctrl = FALSE;

                    if (strncmp(stripped, "if", 2) == 0 &&
                        (stripped[2] == ' ' || stripped[2] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "else", 4) == 0 &&
                             (stripped[4] == '\0' || stripped[4] == ' '))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "for", 3) == 0 &&
                             (stripped[3] == ' ' || stripped[3] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "while", 5) == 0 &&
                             (stripped[5] == ' ' || stripped[5] == '('))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "do", 2) == 0 &&
                             (stripped[2] == '\0' || stripped[2] == ' '))
                        is_ctrl = TRUE;
                    else if (strncmp(stripped, "switch", 6) == 0 &&
                             (stripped[6] == ' ' || stripped[6] == '('))
                        is_ctrl = TRUE;

                    if (!is_ctrl)
                        g_string_append_c(main_body, ';');
                }
            }

            g_string_append_c(main_body, '\n');
        }
    }

    g_strfreev(lines);
}

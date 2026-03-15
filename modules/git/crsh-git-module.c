/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-git-module.c - Git-aware prompt segments and completions
 *
 * This module extends CrshModule and implements three interfaces:
 *   - CrshPromptProvider:     renders " (branch*)" prompt segments
 *   - CrshDirectoryHook:      refreshes cached git state on cd
 *   - CrshCompletionProvider:  completes git branch names
 */

#define CRSH_COMPILATION
#include "crsh-git-module.h"
#include <interfaces/crsh-prompt-provider.h>
#include <interfaces/crsh-directory-hook.h>
#include <interfaces/crsh-completion-provider.h>
#include <boxed/crsh-completion.h>
#include <crsh-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _CrshGitModule
{
    CrshModule  parent_instance;

    gboolean    in_repo;
    gchar      *branch;
    gboolean    dirty;
    gboolean    cache_valid;
};

/* ── forward declarations for interface methods ────────────────────── */

static void crsh_git_module_prompt_provider_init    (CrshPromptProviderInterface    *iface);
static void crsh_git_module_directory_hook_init     (CrshDirectoryHookInterface     *iface);
static void crsh_git_module_completion_provider_init(CrshCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(CrshGitModule, crsh_git_module, CRSH_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_PROMPT_PROVIDER,
                          crsh_git_module_prompt_provider_init)
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_DIRECTORY_HOOK,
                          crsh_git_module_directory_hook_init)
    G_IMPLEMENT_INTERFACE(CRSH_TYPE_COMPLETION_PROVIDER,
                          crsh_git_module_completion_provider_init))

/* ── helpers: run git commands ─────────────────────────────────────── */

/*
 * run_git_command:
 *
 * Spawns a git command synchronously and returns its stdout,
 * stripped of trailing whitespace.  Returns %NULL on failure.
 */
static gchar *
run_git_command(const gchar *cmd)
{
    gchar  *out = NULL;
    gint    status;

    if (!g_spawn_command_line_sync(cmd, &out, NULL, &status, NULL))
    {
        g_free(out);
        return NULL;
    }

    if (!g_spawn_check_wait_status(status, NULL))
    {
        g_free(out);
        return NULL;
    }

    if (out != NULL)
        g_strstrip(out);

    return out;
}

/*
 * refresh_git_state:
 *
 * Re-queries git for the current directory's repository status.
 * Populates in_repo, branch, and dirty fields.  Marks cache valid.
 */
static void
refresh_git_state(CrshGitModule *self)
{
    gchar *result;

    /* reset cached state */
    g_free(self->branch);
    self->branch      = NULL;
    self->in_repo     = FALSE;
    self->dirty       = FALSE;
    self->cache_valid = TRUE;

    /* are we inside a git work tree? */
    result = run_git_command("git rev-parse --is-inside-work-tree");
    if (result == NULL || strcmp(result, "true") != 0)
    {
        g_free(result);
        return;
    }
    g_free(result);

    self->in_repo = TRUE;

    /* current branch name (or HEAD for detached) */
    self->branch = run_git_command("git rev-parse --abbrev-ref HEAD");
    if (self->branch == NULL)
        self->branch = g_strdup("HEAD");

    /* dirty state: any output from porcelain means dirty */
    result = run_git_command("git status --porcelain");
    if (result != NULL && result[0] != '\0')
        self->dirty = TRUE;
    g_free(result);
}

/* ── CrshModule virtual methods ────────────────────────────────────── */

static gboolean
crsh_git_module_activate(CrshModule *module)
{
    CrshGitModule *self = CRSH_GIT_MODULE(module);

    self->cache_valid = FALSE;
    return TRUE;
}

static void
crsh_git_module_deactivate(CrshModule *module)
{
    CrshGitModule *self = CRSH_GIT_MODULE(module);

    g_free(self->branch);
    self->branch      = NULL;
    self->in_repo     = FALSE;
    self->dirty       = FALSE;
    self->cache_valid = FALSE;
}

static const gchar *
crsh_git_module_get_name(CrshModule *module)
{
    (void)module;
    return "git";
}

static const gchar *
crsh_git_module_get_description(CrshModule *module)
{
    (void)module;
    return "Git-aware prompt segments and branch completions";
}

/* ── CrshPromptProvider ────────────────────────────────────────────── */

static gchar *
crsh_git_module_render_prompt(CrshPromptProvider *provider,
                              gpointer            shell)
{
    CrshGitModule *self = CRSH_GIT_MODULE(provider);

    (void)shell;

    if (!self->cache_valid)
        refresh_git_state(self);

    if (!self->in_repo || self->branch == NULL)
        return g_strdup("");

    if (self->dirty)
        return g_strdup_printf(" (%s*)", self->branch);

    return g_strdup_printf(" (%s)", self->branch);
}

static void
crsh_git_module_prompt_provider_init(CrshPromptProviderInterface *iface)
{
    iface->render_prompt = crsh_git_module_render_prompt;
}

/* ── CrshDirectoryHook ─────────────────────────────────────────────── */

static void
crsh_git_module_on_directory_changed(CrshDirectoryHook *hook,
                                     const gchar       *old_path,
                                     const gchar       *new_path)
{
    CrshGitModule *self = CRSH_GIT_MODULE(hook);

    (void)old_path;
    (void)new_path;

    /* invalidate the cache so the next prompt re-queries git */
    self->cache_valid = FALSE;
}

static void
crsh_git_module_directory_hook_init(CrshDirectoryHookInterface *iface)
{
    iface->on_directory_changed = crsh_git_module_on_directory_changed;
}

/* ── CrshCompletionProvider ────────────────────────────────────────── */

/*
 * Returns branch name completions for input lines that look like
 * they want a git branch argument (e.g. "git checkout <prefix>").
 */
static GPtrArray *
crsh_git_module_complete(CrshCompletionProvider *provider,
                         const gchar            *line,
                         guint                   cursor_pos)
{
    CrshGitModule *self = CRSH_GIT_MODULE(provider);
    GPtrArray     *results;
    gchar         *out;
    gchar        **branches;
    gchar        **iter;
    const gchar   *prefix;
    gchar         *word_start;
    gsize          prefix_len;

    (void)cursor_pos;

    if (!self->cache_valid)
        refresh_git_state(self);

    if (!self->in_repo)
        return NULL;

    /* only complete when the line starts with "git " */
    if (!g_str_has_prefix(line, "git "))
        return NULL;

    /* find the last word as the prefix to match against */
    word_start = strrchr(line, ' ');
    if (word_start == NULL)
        return NULL;
    prefix = word_start + 1;
    prefix_len = strlen(prefix);

    /* list all local branches */
    out = run_git_command("git branch --format=%(refname:short)");
    if (out == NULL)
        return NULL;

    branches = g_strsplit(out, "\n", -1);
    g_free(out);

    results = g_ptr_array_new_with_free_func((GDestroyNotify)crsh_completion_free);

    for (iter = branches; *iter != NULL; iter++)
    {
        g_strstrip(*iter);
        if ((*iter)[0] == '\0')
            continue;

        if (prefix_len == 0 || g_str_has_prefix(*iter, prefix))
        {
            CrshCompletion *comp;

            comp = crsh_completion_new(*iter, *iter,
                                       "git branch",
                                       CRSH_COMPLETION_CUSTOM);
            g_ptr_array_add(results, comp);
        }
    }

    g_strfreev(branches);

    if (results->len == 0)
    {
        g_ptr_array_unref(results);
        return NULL;
    }

    return results;
}

static void
crsh_git_module_completion_provider_init(CrshCompletionProviderInterface *iface)
{
    iface->complete = crsh_git_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
crsh_git_module_finalize(GObject *object)
{
    CrshGitModule *self = CRSH_GIT_MODULE(object);

    g_free(self->branch);

    G_OBJECT_CLASS(crsh_git_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
crsh_git_module_class_init(CrshGitModuleClass *klass)
{
    GObjectClass    *object_class = G_OBJECT_CLASS(klass);
    CrshModuleClass *module_class = CRSH_MODULE_CLASS(klass);

    object_class->finalize = crsh_git_module_finalize;

    module_class->activate        = crsh_git_module_activate;
    module_class->deactivate      = crsh_git_module_deactivate;
    module_class->get_name        = crsh_git_module_get_name;
    module_class->get_description = crsh_git_module_get_description;
}

static void
crsh_git_module_init(CrshGitModule *self)
{
    self->in_repo     = FALSE;
    self->branch      = NULL;
    self->dirty       = FALSE;
    self->cache_valid = FALSE;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
crsh_module_register(void)
{
    return CRSH_TYPE_GIT_MODULE;
}

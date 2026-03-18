/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-git-module.c - Git-aware prompt segments and completions
 *
 * This module extends BaconModule and implements three interfaces:
 *   - BaconPromptProvider:     renders " (branch*)" prompt segments
 *   - BaconDirectoryHook:      refreshes cached git state on cd
 *   - BaconCompletionProvider:  completes git branch names
 */

#define BACON_COMPILATION
#include "bacon-git-module.h"
#include <interfaces/bacon-prompt-provider.h>
#include <interfaces/bacon-directory-hook.h>
#include <interfaces/bacon-completion-provider.h>
#include <boxed/bacon-completion.h>
#include <core/bacon-shell.h>
#include <core/bacon-config.h>
#include <bacon-types.h>

#include <gmodule.h>
#include <string.h>

/* ── private instance data ─────────────────────────────────────────── */

struct _BaconGitModule
{
    BaconModule  parent_instance;

    gboolean    in_repo;
    gchar      *branch;
    gboolean    dirty;
    gboolean    cache_valid;
};

/* ── forward declarations for interface methods ────────────────────── */

static void bacon_git_module_prompt_provider_init    (BaconPromptProviderInterface    *iface);
static void bacon_git_module_directory_hook_init     (BaconDirectoryHookInterface     *iface);
static void bacon_git_module_completion_provider_init(BaconCompletionProviderInterface *iface);

/* ── type registration ─────────────────────────────────────────────── */

G_DEFINE_FINAL_TYPE_WITH_CODE(BaconGitModule, bacon_git_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PROMPT_PROVIDER,
                          bacon_git_module_prompt_provider_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_DIRECTORY_HOOK,
                          bacon_git_module_directory_hook_init)
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMPLETION_PROVIDER,
                          bacon_git_module_completion_provider_init))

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
    gchar  *err = NULL;
    gint    status;

    /* Capture stderr to prevent git errors from leaking to the terminal
     * (e.g. "fatal: not a git repository" on first tab press) */
    if (!g_spawn_command_line_sync(cmd, &out, &err, &status, NULL))
    {
        g_free(out);
        g_free(err);
        return NULL;
    }
    g_free(err);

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
refresh_git_state(BaconGitModule *self)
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

/* ── BaconModule virtual methods ────────────────────────────────────── */

static gboolean
bacon_git_module_activate(BaconModule *module)
{
    BaconGitModule *self = BACON_GIT_MODULE(module);

    self->cache_valid = FALSE;
    return TRUE;
}

static void
bacon_git_module_deactivate(BaconModule *module)
{
    BaconGitModule *self = BACON_GIT_MODULE(module);

    g_free(self->branch);
    self->branch      = NULL;
    self->in_repo     = FALSE;
    self->dirty       = FALSE;
    self->cache_valid = FALSE;
}

static const gchar *
bacon_git_module_get_name(BaconModule *module)
{
    (void)module;
    return "git";
}

static const gchar *
bacon_git_module_get_description(BaconModule *module)
{
    (void)module;
    return "Git-aware prompt segments and branch completions";
}

/* ── BaconPromptProvider ────────────────────────────────────────────── */

static gchar *
bacon_git_module_render_prompt(BaconPromptProvider *provider,
                              gpointer            shell)
{
    BaconGitModule *self = BACON_GIT_MODULE(provider);
    const gchar *prompt_fmt;

    /* If prompt_format is empty, an external prompter (e.g. starship)
     * owns the full prompt and already shows git info — skip ours. */
    prompt_fmt = bacon_config_get_prompt_format(
                     bacon_shell_get_config(BACON_SHELL(shell)));
    if (prompt_fmt != NULL && prompt_fmt[0] == '\0')
        return NULL;

    if (!self->cache_valid)
        refresh_git_state(self);

    if (!self->in_repo || self->branch == NULL)
        return NULL;

    if (self->dirty)
        return g_strdup_printf(" (%s*)", self->branch);

    return g_strdup_printf(" (%s)", self->branch);
}

static void
bacon_git_module_prompt_provider_init(BaconPromptProviderInterface *iface)
{
    iface->render_prompt = bacon_git_module_render_prompt;
}

/* ── BaconDirectoryHook ─────────────────────────────────────────────── */

static void
bacon_git_module_on_directory_changed(BaconDirectoryHook *hook,
                                     const gchar       *old_path,
                                     const gchar       *new_path)
{
    BaconGitModule *self = BACON_GIT_MODULE(hook);

    (void)old_path;
    (void)new_path;

    /* invalidate the cache so the next prompt re-queries git */
    self->cache_valid = FALSE;
}

static void
bacon_git_module_directory_hook_init(BaconDirectoryHookInterface *iface)
{
    iface->on_directory_changed = bacon_git_module_on_directory_changed;
}

/* ── BaconCompletionProvider ────────────────────────────────────────── */

/*
 * Returns branch name completions for input lines that look like
 * they want a git branch argument (e.g. "git checkout <prefix>").
 */
static GPtrArray *
bacon_git_module_complete(BaconCompletionProvider *provider,
                         const gchar            *line,
                         guint                   cursor_pos)
{
    BaconGitModule *self = BACON_GIT_MODULE(provider);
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

    results = g_ptr_array_new_with_free_func((GDestroyNotify)bacon_completion_free);

    for (iter = branches; *iter != NULL; iter++)
    {
        g_strstrip(*iter);
        if ((*iter)[0] == '\0')
            continue;

        if (prefix_len == 0 || g_str_has_prefix(*iter, prefix))
        {
            BaconCompletion *comp;

            comp = bacon_completion_new(*iter, *iter,
                                       "git branch",
                                       BACON_COMPLETION_CUSTOM);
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
bacon_git_module_completion_provider_init(BaconCompletionProviderInterface *iface)
{
    iface->complete = bacon_git_module_complete;
}

/* ── GObject lifecycle ─────────────────────────────────────────────── */

static void
bacon_git_module_finalize(GObject *object)
{
    BaconGitModule *self = BACON_GIT_MODULE(object);

    g_free(self->branch);

    G_OBJECT_CLASS(bacon_git_module_parent_class)->finalize(object);
}

/* ── class / instance init ─────────────────────────────────────────── */

static void
bacon_git_module_class_init(BaconGitModuleClass *klass)
{
    GObjectClass    *object_class = G_OBJECT_CLASS(klass);
    BaconModuleClass *module_class = BACON_MODULE_CLASS(klass);

    object_class->finalize = bacon_git_module_finalize;

    module_class->activate        = bacon_git_module_activate;
    module_class->deactivate      = bacon_git_module_deactivate;
    module_class->get_name        = bacon_git_module_get_name;
    module_class->get_description = bacon_git_module_get_description;
}

static void
bacon_git_module_init(BaconGitModule *self)
{
    self->in_repo     = FALSE;
    self->branch      = NULL;
    self->dirty       = FALSE;
    self->cache_valid = FALSE;
}

/* ── module entry point ────────────────────────────────────────────── */

G_MODULE_EXPORT GType
bacon_module_register(void)
{
    return BACON_TYPE_GIT_MODULE;
}

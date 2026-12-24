/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module-manager.c - Module lifecycle manager implementation */

#define BACON_COMPILATION
#include "bacon-module-manager.h"
#include "../core/bacon-subshell-private.h"
#include "bacon-module.h"

#include "../interfaces/bacon-input-filter.h"
#include "../interfaces/bacon-command-interceptor.h"
#include "../interfaces/bacon-output-filter.h"
#include "../interfaces/bacon-prompt-provider.h"
#include "../interfaces/bacon-completion-provider.h"
#include "../interfaces/bacon-directory-hook.h"
#include "../interfaces/bacon-variable-hook.h"
#include "../interfaces/bacon-job-hook.h"
#include "../interfaces/bacon-pipeline-observer.h"
#include "../interfaces/bacon-error-handler.h"
#include "../interfaces/bacon-signal-handler.h"
#include "../interfaces/bacon-startup-shutdown.h"

#include <gmodule.h>
#include <string.h>

/**
 * SECTION:bacon-module-manager
 * @title: BaconModuleManager
 * @short_description: Loads, registers, and dispatches shell modules
 *
 * #BaconModuleManager is the central coordinator for the module system.
 * It handles:
 *
 * - **Loading:** Opening shared libraries via GModule, resolving the
 *   `bacon_module_register` symbol, instantiating the #BaconModule
 *   subclass, and making the library resident.
 *
 * - **Registration:** Auto-detecting which hook interfaces a module
 *   implements, inserting it into priority-sorted hook chains, and
 *   managing the name-to-module mapping.
 *
 * - **Dispatch:** Walking the sorted hook lists for each event type,
 *   skipping inactive modules, and implementing consumable vs.
 *   non-consumable dispatch semantics.
 *
 * - **Context:** Holding weak references to shell objects (shell,
 *   environment, history, job manager) that modules may need.
 *
 * The architecture mirrors GStreamer's plugin/element/pad system:
 * modules are GObject subclasses that implement GInterfaces, and
 * the manager auto-wires them based on interface detection.
 */

/* --- hook entry --- */

/**
 * BaconHookEntry:
 * @module: the module that implements this hook
 * @priority: cached priority for sorting (avoids repeated vfunc calls)
 *
 * An entry in a hook chain, pairing a module with its priority.
 */
typedef struct
{
    BaconModule *module;
    gint        priority;
} BaconHookEntry;

/* --- interface-to-hook mapping table --- */

/**
 * InterfaceHookMapping:
 * @get_type_func: function returning the GType of the interface
 * @hook_type: the BaconHookType this interface maps to
 *
 * Maps a GInterface type to the hook chain it should be registered in.
 * Some interfaces map to multiple hook types (e.g. BaconJobHook maps
 * to STARTED, FINISHED, and STOPPED).
 */
typedef struct
{
    GType       (*get_type_func)(void);
    BaconHookType hook_type;
} InterfaceHookMapping;

/*
 * The static mapping table.  Each interface may appear multiple times
 * if it covers more than one hook type (BaconJobHook has three vfuncs
 * that map to three distinct hook chains).
 */
static const InterfaceHookMapping interface_hook_map[] =
{
    { bacon_input_filter_get_type,        BACON_HOOK_INPUT_FILTER        },
    { bacon_command_interceptor_get_type,  BACON_HOOK_COMMAND_INTERCEPTOR },
    { bacon_output_filter_get_type,       BACON_HOOK_OUTPUT_FILTER       },
    { bacon_prompt_provider_get_type,     BACON_HOOK_PROMPT              },
    { bacon_completion_provider_get_type, BACON_HOOK_COMPLETION          },
    { bacon_directory_hook_get_type,      BACON_HOOK_DIRECTORY_CHANGED   },
    { bacon_variable_hook_get_type,       BACON_HOOK_VARIABLE_CHANGED    },
    { bacon_job_hook_get_type,            BACON_HOOK_JOB_STARTED         },
    { bacon_job_hook_get_type,            BACON_HOOK_JOB_FINISHED        },
    { bacon_job_hook_get_type,            BACON_HOOK_JOB_STOPPED         },
    { bacon_error_handler_get_type,       BACON_HOOK_ERROR               },
    { bacon_signal_handler_get_type,      BACON_HOOK_SIGNAL              },
    { bacon_pipeline_observer_get_type,    BACON_HOOK_PIPELINE_STAGE      },
    { bacon_startup_shutdown_get_type,    BACON_HOOK_STARTUP             },
    { bacon_startup_shutdown_get_type,    BACON_HOOK_SHUTDOWN            },
    { NULL,                              BACON_HOOK_LAST                }
};

/* --- error quark --- */

GQuark
bacon_module_error_quark(
    void
){
    return g_quark_from_static_string("bacon-module-error-quark");
}

/* --- private instance data --- */

struct _BaconModuleManager
{
    GObject     parent_instance;

    GHashTable *modules;                      /* name (gchar*) -> BaconModule* */
    GPtrArray  *hook_lists[BACON_HOOK_LAST];   /* each: GPtrArray of BaconHookEntry* */

    /* weak references to shell context objects */
    gpointer    shell;
    gpointer    environment;
    gpointer    history;
    gpointer    job_manager;
};

G_DEFINE_FINAL_TYPE(BaconModuleManager, bacon_module_manager, G_TYPE_OBJECT)

/* --- internal helpers --- */

static void
hook_entry_free(
    gpointer ptr
){
    g_slice_free(BaconHookEntry, ptr);
}

static BaconHookEntry *
hook_entry_new(
    BaconModule *module,
    gint        priority
){
    BaconHookEntry *entry;

    entry = g_slice_new(BaconHookEntry);
    entry->module   = module;
    entry->priority = priority;

    return entry;
}

static gint
hook_entry_compare(
    gconstpointer a,
    gconstpointer b
){
    const BaconHookEntry *ea;
    const BaconHookEntry *eb;

    ea = *(const BaconHookEntry *const *)a;
    eb = *(const BaconHookEntry *const *)b;

    if (ea->priority < eb->priority)
        return -1;
    if (ea->priority > eb->priority)
        return 1;
    return 0;
}

/**
 * sort_hook_list:
 * @list: a #GPtrArray of #BaconHookEntry pointers
 *
 * Sorts the hook list by priority (ascending).
 */
static void
sort_hook_list(
    GPtrArray *list
){
    g_ptr_array_sort(list, hook_entry_compare);
}

/**
 * register_module_hooks:
 * @self: the module manager
 * @module: the module to register hooks for
 *
 * Auto-detects which interfaces @module implements and inserts
 * hook entries into the appropriate hook chains.
 */
static void
register_module_hooks(
    BaconModuleManager *self,
    BaconModule        *module
){
    GType module_type;
    gint priority;
    gint i;

    module_type = G_OBJECT_TYPE(module);
    priority = bacon_module_get_priority(module);

    for (i = 0; interface_hook_map[i].get_type_func != NULL; i++)
    {
        GType iface_type;

        iface_type = interface_hook_map[i].get_type_func();
        if (g_type_is_a(module_type, iface_type))
        {
            BaconHookEntry *entry;
            BaconHookType hook_type;

            hook_type = interface_hook_map[i].hook_type;
            entry = hook_entry_new(module, priority);
            g_ptr_array_add(self->hook_lists[hook_type], entry);
            sort_hook_list(self->hook_lists[hook_type]);
        }
    }
}

/**
 * unregister_module_hooks:
 * @self: the module manager
 * @module: the module to remove from hook chains
 *
 * Removes all hook entries for @module from every hook chain.
 */
static void
unregister_module_hooks(
    BaconModuleManager *self,
    BaconModule        *module
){
    gint h;

    for (h = 0; h < BACON_HOOK_LAST; h++)
    {
        GPtrArray *list;
        guint i;

        list = self->hook_lists[h];
        for (i = list->len; i > 0; i--)
        {
            BaconHookEntry *entry;

            entry = (BaconHookEntry *)g_ptr_array_index(list, i - 1);
            if (entry->module == module)
                g_ptr_array_remove_index(list, i - 1);
        }
    }
}

/* --- weak reference callbacks --- */

static void
shell_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    BaconModuleManager *self;

    self = BACON_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->shell = NULL;
}

static void
environment_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    BaconModuleManager *self;

    self = BACON_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->environment = NULL;
}

static void
history_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    BaconModuleManager *self;

    self = BACON_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->history = NULL;
}

static void
job_manager_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    BaconModuleManager *self;

    self = BACON_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->job_manager = NULL;
}

/* --- GObject lifecycle --- */

static void
bacon_module_manager_finalize(
    GObject *object
){
    BaconModuleManager *self;
    gint i;

    self = BACON_MODULE_MANAGER(object);

    /* clear weak references */
    if (self->shell != NULL)
        g_object_weak_unref(G_OBJECT(self->shell), shell_weak_notify, self);
    if (self->environment != NULL)
        g_object_weak_unref(G_OBJECT(self->environment), environment_weak_notify, self);
    if (self->history != NULL)
        g_object_weak_unref(G_OBJECT(self->history), history_weak_notify, self);
    if (self->job_manager != NULL)
        g_object_weak_unref(G_OBJECT(self->job_manager), job_manager_weak_notify, self);

    /* free hook lists */
    for (i = 0; i < BACON_HOOK_LAST; i++)
        g_ptr_array_unref(self->hook_lists[i]);

    /* modules hash table unrefs each module via its destroy notify */
    g_hash_table_unref(self->modules);

    G_OBJECT_CLASS(bacon_module_manager_parent_class)->finalize(object);
}

static void
bacon_module_manager_class_init(
    BaconModuleManagerClass *klass
){
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = bacon_module_manager_finalize;
}

static void
bacon_module_manager_init(
    BaconModuleManager *self
){
    gint i;

    self->modules = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_object_unref);

    for (i = 0; i < BACON_HOOK_LAST; i++)
        self->hook_lists[i] = g_ptr_array_new_with_free_func(hook_entry_free);

    self->shell       = NULL;
    self->environment = NULL;
    self->history     = NULL;
    self->job_manager = NULL;
}

/* --- construction --- */

BaconModuleManager *
bacon_module_manager_new(
    void
){
    return (BaconModuleManager *)g_object_new(BACON_TYPE_MODULE_MANAGER, NULL);
}

/* --- module loading --- */

BaconModule *
bacon_module_manager_load_module(
    BaconModuleManager  *self,
    const gchar        *path,
    GError            **error
){
    GModule *gmod;
    BaconModuleRegisterFunc register_func;
    GType module_type;
    BaconModule *module;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(path != NULL, NULL);
    g_return_val_if_fail(error == NULL || *error == NULL, NULL);

    /* step 1: open the shared library.
     * G_MODULE_BIND_LOCAL keeps each module's symbols (especially the
     * common bacon_module_register entry point) out of the global scope
     * so that dlsym resolves the correct function per handle. */
    gmod = g_module_open(path, G_MODULE_BIND_LAZY | G_MODULE_BIND_LOCAL);
    if (gmod == NULL)
    {
        g_set_error(error,
                    BACON_MODULE_ERROR,
                    BACON_MODULE_ERROR_LOAD,
                    "Failed to load module '%s': %s",
                    path, g_module_error());
        return NULL;
    }

    /* step 2: resolve the registration symbol */
    register_func = NULL;
    if (!g_module_symbol(gmod, "bacon_module_register",
                         (gpointer *)&register_func) ||
        register_func == NULL)
    {
        g_set_error(error,
                    BACON_MODULE_ERROR,
                    BACON_MODULE_ERROR_SYMBOL,
                    "Module '%s' does not export 'bacon_module_register'",
                    path);
        g_module_close(gmod);
        return NULL;
    }

    /* step 3: call the registration function to get the GType */
    module_type = register_func();

    /* step 4: verify it is a BaconModule subclass */
    if (!g_type_is_a(module_type, BACON_TYPE_MODULE))
    {
        g_set_error(error,
                    BACON_MODULE_ERROR,
                    BACON_MODULE_ERROR_TYPE,
                    "Module '%s' registered type '%s' which is not a "
                    "BaconModule subclass",
                    path, g_type_name(module_type));
        g_module_close(gmod);
        return NULL;
    }

    /* step 5: instantiate the module */
    module = (BaconModule *)g_object_new(module_type, NULL);

    /* step 6: register with the manager */
    if (!bacon_module_manager_register(self, module))
    {
        g_set_error(error,
                    BACON_MODULE_ERROR,
                    BACON_MODULE_ERROR_REGISTER,
                    "Module '%s' (name '%s') could not be registered "
                    "(duplicate name?)",
                    path, bacon_module_get_name(module));
        g_object_unref(module);
        g_module_close(gmod);
        return NULL;
    }

    /* step 7: make the library resident so it is never unloaded */
    g_module_make_resident(gmod);

    /* A copy of the shell in another process loads the same file. */
    g_object_set_data_full(G_OBJECT(module), BACON_MODULE_PATH_KEY,
                           g_canonicalize_filename(path, NULL), g_free);

    /* the manager took a ref via register; drop our construction ref */
    g_object_unref(module);

    return module;
}

guint
bacon_module_manager_load_from_directory(
    BaconModuleManager *self,
    const gchar       *directory
){
    GDir *dir;
    GError *error;
    const gchar *filename;
    guint loaded;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), 0);
    g_return_val_if_fail(directory != NULL, 0);

    error = NULL;
    dir = g_dir_open(directory, 0, &error);
    if (dir == NULL)
    {
        g_warning("bacon-module-manager: cannot open directory '%s': %s",
                  directory, error->message);
        g_error_free(error);
        return 0;
    }

    loaded = 0;
    while ((filename = g_dir_read_name(dir)) != NULL)
    {
        gchar *path;

        if (!g_str_has_suffix(filename, ".so"))
            continue;

        path = g_build_filename(directory, filename, NULL);
        error = NULL;
        if (bacon_module_manager_load_module(self, path, &error) != NULL)
        {
            loaded++;
        }
        else
        {
            g_warning("bacon-module-manager: failed to load '%s': %s",
                      path, error->message);
            g_error_free(error);
        }

        g_free(path);
    }

    g_dir_close(dir);
    return loaded;
}

/* --- registration --- */

gboolean
bacon_module_manager_register(
    BaconModuleManager *self,
    BaconModule        *module
){
    const gchar *name;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);
    g_return_val_if_fail(BACON_IS_MODULE(module), FALSE);

    name = bacon_module_get_name(module);
    g_return_val_if_fail(name != NULL, FALSE);

    /* reject duplicates */
    if (g_hash_table_contains(self->modules, name))
        return FALSE;

    /* take a reference and store */
    g_object_ref(module);
    g_hash_table_insert(self->modules, g_strdup(name), module);

    /* auto-detect interfaces and populate hook chains */
    register_module_hooks(self, module);

    return TRUE;
}

gboolean
bacon_module_manager_unregister(
    BaconModuleManager *self,
    const gchar       *name
){
    BaconModule *module;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);
    g_return_val_if_fail(name != NULL, FALSE);

    module = (BaconModule *)g_hash_table_lookup(self->modules, name);
    if (module == NULL)
        return FALSE;

    /* deactivate if active */
    if (bacon_module_is_active(module))
        bacon_module_deactivate(module);

    /* remove from all hook chains */
    unregister_module_hooks(self, module);

    /* remove from hash (releases reference) */
    g_hash_table_remove(self->modules, name);

    return TRUE;
}

BaconModule *
bacon_module_manager_get_module(
    BaconModuleManager *self,
    const gchar       *name
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    return (BaconModule *)g_hash_table_lookup(self->modules, name);
}

GList *
bacon_module_manager_list_modules(
    BaconModuleManager *self
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);

    return g_hash_table_get_values(self->modules);
}

/* --- lifecycle --- */

void
bacon_module_manager_activate_all(
    BaconModuleManager *self
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
    {
        BaconModule *module;

        module = BACON_MODULE(value);
        if (!bacon_module_is_active(module))
        {
            if (!bacon_module_activate(module))
            {
                g_warning("bacon-module-manager: failed to activate module '%s'",
                          bacon_module_get_name(module));
            }
        }
    }
}

void
bacon_module_manager_deactivate_all(
    BaconModuleManager *self
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
    {
        BaconModule *module;

        module = BACON_MODULE(value);
        if (bacon_module_is_active(module))
            bacon_module_deactivate(module);
    }
}

void
bacon_module_manager_set_config(
    BaconModuleManager *self,
    gpointer           config
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
        bacon_module_configure(BACON_MODULE(value), config);
}

/* --- context setters/getters --- */

void
bacon_module_manager_set_shell(
    BaconModuleManager *self,
    gpointer           shell
){
    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    if (self->shell != NULL)
        g_object_weak_unref(G_OBJECT(self->shell), shell_weak_notify, self);

    self->shell = shell;

    if (self->shell != NULL)
        g_object_weak_ref(G_OBJECT(self->shell), shell_weak_notify, self);
}

gpointer
bacon_module_manager_get_shell(
    BaconModuleManager *self
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    return self->shell;
}

void
bacon_module_manager_set_environment(
    BaconModuleManager *self,
    gpointer           environment
){
    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    if (self->environment != NULL)
        g_object_weak_unref(G_OBJECT(self->environment), environment_weak_notify, self);

    self->environment = environment;

    if (self->environment != NULL)
        g_object_weak_ref(G_OBJECT(self->environment), environment_weak_notify, self);
}

gpointer
bacon_module_manager_get_environment(
    BaconModuleManager *self
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    return self->environment;
}

void
bacon_module_manager_set_history(
    BaconModuleManager *self,
    gpointer           history
){
    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    if (self->history != NULL)
        g_object_weak_unref(G_OBJECT(self->history), history_weak_notify, self);

    self->history = history;

    if (self->history != NULL)
        g_object_weak_ref(G_OBJECT(self->history), history_weak_notify, self);
}

gpointer
bacon_module_manager_get_history(
    BaconModuleManager *self
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    return self->history;
}

void
bacon_module_manager_set_job_manager(
    BaconModuleManager *self,
    gpointer           job_manager
){
    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    if (self->job_manager != NULL)
        g_object_weak_unref(G_OBJECT(self->job_manager), job_manager_weak_notify, self);

    self->job_manager = job_manager;

    if (self->job_manager != NULL)
        g_object_weak_ref(G_OBJECT(self->job_manager), job_manager_weak_notify, self);
}

gpointer
bacon_module_manager_get_job_manager(
    BaconModuleManager *self
){
    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    return self->job_manager;
}

/* --- hook dispatch: consumable --- */

gchar *
bacon_module_manager_dispatch_input_filter(
    BaconModuleManager *self,
    const gchar       *text,
    gsize              len,
    gsize             *out_len
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    if (out_len != NULL)
        *out_len = 0;

    list = self->hook_lists[BACON_HOOK_INPUT_FILTER];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        gchar *result;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        result = bacon_input_filter_filter_input(
                     BACON_INPUT_FILTER(entry->module),
                     text, len, out_len);
        if (result != NULL)
            return result;
    }

    return NULL;
}

gboolean
bacon_module_manager_dispatch_command_interceptor(
    BaconModuleManager *self,
    gpointer           pipeline,
    gint              *exit_code
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[BACON_HOOK_COMMAND_INTERCEPTOR];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        if (bacon_command_interceptor_intercept_command(
                BACON_COMMAND_INTERCEPTOR(entry->module),
                pipeline, exit_code))
        {
            return TRUE;
        }
    }

    return FALSE;
}

/*
 * NOTE: unlike every other dispatcher here, this one has no call site in
 * the shell, and that is deliberate rather than an oversight.
 *
 * Filtering output would mean routing every child process's stdout back
 * through the shell, which today goes straight to the inherited file
 * descriptor.  Capturing it would cost a pipe and a copy per command,
 * break interactive programs that expect a tty, and change the meaning
 * of redirections -- an architectural change, not a missing line.
 *
 * No first-party module implements BaconOutputFilter.  The interface and
 * this dispatcher are kept so the capability can be wired up if the
 * execution model ever gains an output-capture path; until then,
 * BaconOutputFilter is declared but never fired, and docs/modules.org
 * says so.
 */
gboolean
bacon_module_manager_has_output_filter(
    BaconModuleManager *self
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[BACON_HOOK_OUTPUT_FILTER];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (bacon_module_is_active(entry->module))
            return TRUE;
    }

    return FALSE;
}

gchar *
bacon_module_manager_dispatch_output_filter(
    BaconModuleManager *self,
    const gchar       *text,
    gsize              len,
    gsize             *out_len
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    if (out_len != NULL)
        *out_len = 0;

    list = self->hook_lists[BACON_HOOK_OUTPUT_FILTER];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        gchar *result;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        result = bacon_output_filter_filter_output(
                     BACON_OUTPUT_FILTER(entry->module),
                     text, len, out_len);
        if (result != NULL)
            return result;
    }

    return NULL;
}

gboolean
bacon_module_manager_dispatch_error(
    BaconModuleManager *self,
    gpointer           pipeline,
    const GError      *error,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[BACON_HOOK_ERROR];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        gboolean claimed;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        /*
         * Error dispatch is first-claim: the first active handler
         * that returns TRUE owns the error and short-circuits the
         * chain (matching input-filter/command-interceptor semantics).
         */
        claimed = bacon_error_handler_handle_error(
                      BACON_ERROR_HANDLER(entry->module),
                      pipeline, error, exit_code);
        if (claimed)
            return TRUE;
    }

    return FALSE;
}

gboolean
bacon_module_manager_dispatch_signal(
    BaconModuleManager *self,
    gint               signum
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[BACON_HOOK_SIGNAL];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        gboolean claimed;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        /*
         * Signal dispatch is first-claim, like error dispatch: the
         * first active handler that accepts the signal consumes it.
         * Note that this entry point is normally reached from a safe
         * context (the self-pipe drain), not directly from a signal
         * handler, so implementations may use ordinary GLib/GObject
         * calls.
         */
        claimed = bacon_signal_handler_handle_signal(
                      BACON_SIGNAL_HANDLER(entry->module), signum);
        if (claimed)
            return TRUE;
    }

    return FALSE;
}

/* --- hook dispatch: non-consumable (accumulating) --- */

GPtrArray *
bacon_module_manager_dispatch_prompt(
    BaconModuleManager *self,
    gpointer           shell
){
    GPtrArray *segments;
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);

    segments = g_ptr_array_new_with_free_func(g_free);

    list = self->hook_lists[BACON_HOOK_PROMPT];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        gchar *segment;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        segment = bacon_prompt_provider_render_prompt(
                      BACON_PROMPT_PROVIDER(entry->module), shell);
        if (segment != NULL)
            g_ptr_array_add(segments, segment);
    }

    return segments;
}

GPtrArray *
bacon_module_manager_dispatch_completion(
    BaconModuleManager *self,
    const gchar       *line,
    guint              cursor_pos
){
    GPtrArray *merged;
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(BACON_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(line != NULL, NULL);

    merged = NULL;

    list = self->hook_lists[BACON_HOOK_COMPLETION];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;
        GPtrArray *completions;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        completions = bacon_completion_provider_complete(
                          BACON_COMPLETION_PROVIDER(entry->module),
                          line, cursor_pos);
        if (completions != NULL)
        {
            guint j;

            if (merged == NULL)
                merged = g_ptr_array_new_with_free_func(g_free);

            for (j = 0; j < completions->len; j++)
            {
                g_ptr_array_add(merged,
                                g_strdup((const gchar *)g_ptr_array_index(completions, j)));
            }
            g_ptr_array_unref(completions);
        }
    }

    return merged;
}

/* --- hook dispatch: non-consumable (call all) --- */

void
bacon_module_manager_dispatch_directory_changed(
    BaconModuleManager *self,
    const gchar       *old_path,
    const gchar       *new_path
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_DIRECTORY_CHANGED];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_directory_hook_on_directory_changed(
            BACON_DIRECTORY_HOOK(entry->module), old_path, new_path);
    }
}

void
bacon_module_manager_dispatch_variable_changed(
    BaconModuleManager *self,
    const gchar       *name,
    const gchar       *old_value,
    const gchar       *new_value
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_VARIABLE_CHANGED];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_variable_hook_on_variable_changed(
            BACON_VARIABLE_HOOK(entry->module), name, old_value, new_value);
    }
}

void
bacon_module_manager_dispatch_job_started(
    BaconModuleManager *self,
    gpointer           job
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_JOB_STARTED];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_job_hook_on_job_started(
            BACON_JOB_HOOK(entry->module), job);
    }
}

void
bacon_module_manager_dispatch_job_finished(
    BaconModuleManager *self,
    gpointer           job,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_JOB_FINISHED];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_job_hook_on_job_finished(
            BACON_JOB_HOOK(entry->module), job, exit_code);
    }
}

void
bacon_module_manager_dispatch_job_stopped(
    BaconModuleManager *self,
    gpointer           job
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_JOB_STOPPED];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_job_hook_on_job_stopped(
            BACON_JOB_HOOK(entry->module), job);
    }
}

void
bacon_module_manager_dispatch_pipeline_stage_started(
    BaconModuleManager *self,
    gpointer           pipeline,
    guint              stage_index
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_PIPELINE_STAGE];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_pipeline_observer_on_stage_started(
            BACON_PIPELINE_OBSERVER(entry->module), pipeline, stage_index);
    }
}

void
bacon_module_manager_dispatch_pipeline_stage_completed(
    BaconModuleManager *self,
    gpointer           pipeline,
    guint              stage_index,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_PIPELINE_STAGE];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_pipeline_observer_on_stage_completed(
            BACON_PIPELINE_OBSERVER(entry->module), pipeline, stage_index,
            exit_code);
    }
}

void
bacon_module_manager_dispatch_startup(
    BaconModuleManager *self,
    gpointer           shell
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_STARTUP];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_startup_shutdown_on_startup(
            BACON_STARTUP_SHUTDOWN(entry->module), shell);
    }
}

void
bacon_module_manager_dispatch_shutdown(
    BaconModuleManager *self,
    gpointer           shell
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(BACON_IS_MODULE_MANAGER(self));

    list = self->hook_lists[BACON_HOOK_SHUTDOWN];
    for (i = 0; i < list->len; i++)
    {
        BaconHookEntry *entry;

        entry = (BaconHookEntry *)g_ptr_array_index(list, i);
        if (!bacon_module_is_active(entry->module))
            continue;

        bacon_startup_shutdown_on_shutdown(
            BACON_STARTUP_SHUTDOWN(entry->module), shell);
    }
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module-manager.c - Module lifecycle manager implementation */

#define CRSH_COMPILATION
#include "crsh-module-manager.h"
#include "crsh-module.h"

#include "../interfaces/crsh-input-filter.h"
#include "../interfaces/crsh-command-interceptor.h"
#include "../interfaces/crsh-output-filter.h"
#include "../interfaces/crsh-prompt-provider.h"
#include "../interfaces/crsh-completion-provider.h"
#include "../interfaces/crsh-directory-hook.h"
#include "../interfaces/crsh-variable-hook.h"
#include "../interfaces/crsh-job-hook.h"

#include <gmodule.h>
#include <string.h>

/**
 * SECTION:crsh-module-manager
 * @title: CrshModuleManager
 * @short_description: Loads, registers, and dispatches shell modules
 *
 * #CrshModuleManager is the central coordinator for the module system.
 * It handles:
 *
 * - **Loading:** Opening shared libraries via GModule, resolving the
 *   `crsh_module_register` symbol, instantiating the #CrshModule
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
 * CrshHookEntry:
 * @module: the module that implements this hook
 * @priority: cached priority for sorting (avoids repeated vfunc calls)
 *
 * An entry in a hook chain, pairing a module with its priority.
 */
typedef struct
{
    CrshModule *module;
    gint        priority;
} CrshHookEntry;

/* --- interface-to-hook mapping table --- */

/**
 * InterfaceHookMapping:
 * @get_type_func: function returning the GType of the interface
 * @hook_type: the CrshHookType this interface maps to
 *
 * Maps a GInterface type to the hook chain it should be registered in.
 * Some interfaces map to multiple hook types (e.g. CrshJobHook maps
 * to STARTED, FINISHED, and STOPPED).
 */
typedef struct
{
    GType       (*get_type_func)(void);
    CrshHookType hook_type;
} InterfaceHookMapping;

/*
 * The static mapping table.  Each interface may appear multiple times
 * if it covers more than one hook type (CrshJobHook has three vfuncs
 * that map to three distinct hook chains).
 *
 * Interfaces that do not yet have header files (error hook, pipeline
 * stage hook, signal hook, lifecycle hook) are not listed here.  When
 * those interfaces are defined, add entries to this table and the
 * corresponding dispatch functions will begin auto-detecting them.
 */
static const InterfaceHookMapping interface_hook_map[] =
{
    { crsh_input_filter_get_type,        CRSH_HOOK_INPUT_FILTER        },
    { crsh_command_interceptor_get_type,  CRSH_HOOK_COMMAND_INTERCEPTOR },
    { crsh_output_filter_get_type,       CRSH_HOOK_OUTPUT_FILTER       },
    { crsh_prompt_provider_get_type,     CRSH_HOOK_PROMPT              },
    { crsh_completion_provider_get_type, CRSH_HOOK_COMPLETION          },
    { crsh_directory_hook_get_type,      CRSH_HOOK_DIRECTORY_CHANGED   },
    { crsh_variable_hook_get_type,       CRSH_HOOK_VARIABLE_CHANGED    },
    { crsh_job_hook_get_type,            CRSH_HOOK_JOB_STARTED         },
    { crsh_job_hook_get_type,            CRSH_HOOK_JOB_FINISHED        },
    { crsh_job_hook_get_type,            CRSH_HOOK_JOB_STOPPED         },
    { NULL,                              CRSH_HOOK_LAST                }
};

/* --- error quark --- */

GQuark
crsh_module_error_quark(
    void
){
    return g_quark_from_static_string("crsh-module-error-quark");
}

/* --- private instance data --- */

struct _CrshModuleManager
{
    GObject     parent_instance;

    GHashTable *modules;                      /* name (gchar*) -> CrshModule* */
    GPtrArray  *hook_lists[CRSH_HOOK_LAST];   /* each: GPtrArray of CrshHookEntry* */

    /* weak references to shell context objects */
    gpointer    shell;
    gpointer    environment;
    gpointer    history;
    gpointer    job_manager;
};

G_DEFINE_FINAL_TYPE(CrshModuleManager, crsh_module_manager, G_TYPE_OBJECT)

/* --- internal helpers --- */

static void
hook_entry_free(
    gpointer ptr
){
    g_slice_free(CrshHookEntry, ptr);
}

static CrshHookEntry *
hook_entry_new(
    CrshModule *module,
    gint        priority
){
    CrshHookEntry *entry;

    entry = g_slice_new(CrshHookEntry);
    entry->module   = module;
    entry->priority = priority;

    return entry;
}

static gint
hook_entry_compare(
    gconstpointer a,
    gconstpointer b
){
    const CrshHookEntry *ea;
    const CrshHookEntry *eb;

    ea = *(const CrshHookEntry *const *)a;
    eb = *(const CrshHookEntry *const *)b;

    if (ea->priority < eb->priority)
        return -1;
    if (ea->priority > eb->priority)
        return 1;
    return 0;
}

/**
 * sort_hook_list:
 * @list: a #GPtrArray of #CrshHookEntry pointers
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
    CrshModuleManager *self,
    CrshModule        *module
){
    GType module_type;
    gint priority;
    gint i;

    module_type = G_OBJECT_TYPE(module);
    priority = crsh_module_get_priority(module);

    for (i = 0; interface_hook_map[i].get_type_func != NULL; i++)
    {
        GType iface_type;

        iface_type = interface_hook_map[i].get_type_func();
        if (g_type_is_a(module_type, iface_type))
        {
            CrshHookEntry *entry;
            CrshHookType hook_type;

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
    CrshModuleManager *self,
    CrshModule        *module
){
    gint h;

    for (h = 0; h < CRSH_HOOK_LAST; h++)
    {
        GPtrArray *list;
        guint i;

        list = self->hook_lists[h];
        for (i = list->len; i > 0; i--)
        {
            CrshHookEntry *entry;

            entry = (CrshHookEntry *)g_ptr_array_index(list, i - 1);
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
    CrshModuleManager *self;

    self = CRSH_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->shell = NULL;
}

static void
environment_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    CrshModuleManager *self;

    self = CRSH_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->environment = NULL;
}

static void
history_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    CrshModuleManager *self;

    self = CRSH_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->history = NULL;
}

static void
job_manager_weak_notify(
    gpointer  data,
    GObject  *where_the_object_was
){
    CrshModuleManager *self;

    self = CRSH_MODULE_MANAGER(data);
    (void)where_the_object_was;
    self->job_manager = NULL;
}

/* --- GObject lifecycle --- */

static void
crsh_module_manager_finalize(
    GObject *object
){
    CrshModuleManager *self;
    gint i;

    self = CRSH_MODULE_MANAGER(object);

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
    for (i = 0; i < CRSH_HOOK_LAST; i++)
        g_ptr_array_unref(self->hook_lists[i]);

    /* modules hash table unrefs each module via its destroy notify */
    g_hash_table_unref(self->modules);

    G_OBJECT_CLASS(crsh_module_manager_parent_class)->finalize(object);
}

static void
crsh_module_manager_class_init(
    CrshModuleManagerClass *klass
){
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = crsh_module_manager_finalize;
}

static void
crsh_module_manager_init(
    CrshModuleManager *self
){
    gint i;

    self->modules = g_hash_table_new_full(g_str_hash, g_str_equal,
                                           g_free, g_object_unref);

    for (i = 0; i < CRSH_HOOK_LAST; i++)
        self->hook_lists[i] = g_ptr_array_new_with_free_func(hook_entry_free);

    self->shell       = NULL;
    self->environment = NULL;
    self->history     = NULL;
    self->job_manager = NULL;
}

/* --- construction --- */

CrshModuleManager *
crsh_module_manager_new(
    void
){
    return (CrshModuleManager *)g_object_new(CRSH_TYPE_MODULE_MANAGER, NULL);
}

/* --- module loading --- */

CrshModule *
crsh_module_manager_load_module(
    CrshModuleManager  *self,
    const gchar        *path,
    GError            **error
){
    GModule *gmod;
    CrshModuleRegisterFunc register_func;
    GType module_type;
    CrshModule *module;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(path != NULL, NULL);
    g_return_val_if_fail(error == NULL || *error == NULL, NULL);

    /* step 1: open the shared library */
    gmod = g_module_open(path, G_MODULE_BIND_LAZY);
    if (gmod == NULL)
    {
        g_set_error(error,
                    CRSH_MODULE_ERROR,
                    CRSH_MODULE_ERROR_LOAD,
                    "Failed to load module '%s': %s",
                    path, g_module_error());
        return NULL;
    }

    /* step 2: resolve the registration symbol */
    register_func = NULL;
    if (!g_module_symbol(gmod, "crsh_module_register",
                         (gpointer *)&register_func) ||
        register_func == NULL)
    {
        g_set_error(error,
                    CRSH_MODULE_ERROR,
                    CRSH_MODULE_ERROR_SYMBOL,
                    "Module '%s' does not export 'crsh_module_register'",
                    path);
        g_module_close(gmod);
        return NULL;
    }

    /* step 3: call the registration function to get the GType */
    module_type = register_func();

    /* step 4: verify it is a CrshModule subclass */
    if (!g_type_is_a(module_type, CRSH_TYPE_MODULE))
    {
        g_set_error(error,
                    CRSH_MODULE_ERROR,
                    CRSH_MODULE_ERROR_TYPE,
                    "Module '%s' registered type '%s' which is not a "
                    "CrshModule subclass",
                    path, g_type_name(module_type));
        g_module_close(gmod);
        return NULL;
    }

    /* step 5: instantiate the module */
    module = (CrshModule *)g_object_new(module_type, NULL);

    /* step 6: register with the manager */
    if (!crsh_module_manager_register(self, module))
    {
        g_set_error(error,
                    CRSH_MODULE_ERROR,
                    CRSH_MODULE_ERROR_REGISTER,
                    "Module '%s' (name '%s') could not be registered "
                    "(duplicate name?)",
                    path, crsh_module_get_name(module));
        g_object_unref(module);
        g_module_close(gmod);
        return NULL;
    }

    /* step 7: make the library resident so it is never unloaded */
    g_module_make_resident(gmod);

    /* the manager took a ref via register; drop our construction ref */
    g_object_unref(module);

    return module;
}

guint
crsh_module_manager_load_from_directory(
    CrshModuleManager *self,
    const gchar       *directory
){
    GDir *dir;
    GError *error;
    const gchar *filename;
    guint loaded;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), 0);
    g_return_val_if_fail(directory != NULL, 0);

    error = NULL;
    dir = g_dir_open(directory, 0, &error);
    if (dir == NULL)
    {
        g_warning("crsh-module-manager: cannot open directory '%s': %s",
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
        if (crsh_module_manager_load_module(self, path, &error) != NULL)
        {
            loaded++;
        }
        else
        {
            g_warning("crsh-module-manager: failed to load '%s': %s",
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
crsh_module_manager_register(
    CrshModuleManager *self,
    CrshModule        *module
){
    const gchar *name;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), FALSE);
    g_return_val_if_fail(CRSH_IS_MODULE(module), FALSE);

    name = crsh_module_get_name(module);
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
crsh_module_manager_unregister(
    CrshModuleManager *self,
    const gchar       *name
){
    CrshModule *module;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), FALSE);
    g_return_val_if_fail(name != NULL, FALSE);

    module = (CrshModule *)g_hash_table_lookup(self->modules, name);
    if (module == NULL)
        return FALSE;

    /* deactivate if active */
    if (crsh_module_is_active(module))
        crsh_module_deactivate(module);

    /* remove from all hook chains */
    unregister_module_hooks(self, module);

    /* remove from hash (releases reference) */
    g_hash_table_remove(self->modules, name);

    return TRUE;
}

CrshModule *
crsh_module_manager_get_module(
    CrshModuleManager *self,
    const gchar       *name
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(name != NULL, NULL);

    return (CrshModule *)g_hash_table_lookup(self->modules, name);
}

GList *
crsh_module_manager_list_modules(
    CrshModuleManager *self
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);

    return g_hash_table_get_values(self->modules);
}

/* --- lifecycle --- */

void
crsh_module_manager_activate_all(
    CrshModuleManager *self
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
    {
        CrshModule *module;

        module = CRSH_MODULE(value);
        if (!crsh_module_is_active(module))
        {
            if (!crsh_module_activate(module))
            {
                g_warning("crsh-module-manager: failed to activate module '%s'",
                          crsh_module_get_name(module));
            }
        }
    }
}

void
crsh_module_manager_deactivate_all(
    CrshModuleManager *self
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
    {
        CrshModule *module;

        module = CRSH_MODULE(value);
        if (crsh_module_is_active(module))
            crsh_module_deactivate(module);
    }
}

void
crsh_module_manager_set_config(
    CrshModuleManager *self,
    gpointer           config
){
    GHashTableIter iter;
    gpointer key;
    gpointer value;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    g_hash_table_iter_init(&iter, self->modules);
    while (g_hash_table_iter_next(&iter, &key, &value))
        crsh_module_configure(CRSH_MODULE(value), config);
}

/* --- context setters/getters --- */

void
crsh_module_manager_set_shell(
    CrshModuleManager *self,
    gpointer           shell
){
    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    if (self->shell != NULL)
        g_object_weak_unref(G_OBJECT(self->shell), shell_weak_notify, self);

    self->shell = shell;

    if (self->shell != NULL)
        g_object_weak_ref(G_OBJECT(self->shell), shell_weak_notify, self);
}

gpointer
crsh_module_manager_get_shell(
    CrshModuleManager *self
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    return self->shell;
}

void
crsh_module_manager_set_environment(
    CrshModuleManager *self,
    gpointer           environment
){
    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    if (self->environment != NULL)
        g_object_weak_unref(G_OBJECT(self->environment), environment_weak_notify, self);

    self->environment = environment;

    if (self->environment != NULL)
        g_object_weak_ref(G_OBJECT(self->environment), environment_weak_notify, self);
}

gpointer
crsh_module_manager_get_environment(
    CrshModuleManager *self
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    return self->environment;
}

void
crsh_module_manager_set_history(
    CrshModuleManager *self,
    gpointer           history
){
    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    if (self->history != NULL)
        g_object_weak_unref(G_OBJECT(self->history), history_weak_notify, self);

    self->history = history;

    if (self->history != NULL)
        g_object_weak_ref(G_OBJECT(self->history), history_weak_notify, self);
}

gpointer
crsh_module_manager_get_history(
    CrshModuleManager *self
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    return self->history;
}

void
crsh_module_manager_set_job_manager(
    CrshModuleManager *self,
    gpointer           job_manager
){
    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    if (self->job_manager != NULL)
        g_object_weak_unref(G_OBJECT(self->job_manager), job_manager_weak_notify, self);

    self->job_manager = job_manager;

    if (self->job_manager != NULL)
        g_object_weak_ref(G_OBJECT(self->job_manager), job_manager_weak_notify, self);
}

gpointer
crsh_module_manager_get_job_manager(
    CrshModuleManager *self
){
    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    return self->job_manager;
}

/* --- hook dispatch: consumable --- */

gchar *
crsh_module_manager_dispatch_input_filter(
    CrshModuleManager *self,
    const gchar       *text,
    gsize              len,
    gsize             *out_len
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    if (out_len != NULL)
        *out_len = 0;

    list = self->hook_lists[CRSH_HOOK_INPUT_FILTER];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;
        gchar *result;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        result = crsh_input_filter_filter_input(
                     CRSH_INPUT_FILTER(entry->module),
                     text, len, out_len);
        if (result != NULL)
            return result;
    }

    return NULL;
}

gboolean
crsh_module_manager_dispatch_command_interceptor(
    CrshModuleManager *self,
    gpointer           pipeline,
    gint              *exit_code
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[CRSH_HOOK_COMMAND_INTERCEPTOR];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        if (crsh_command_interceptor_intercept_command(
                CRSH_COMMAND_INTERCEPTOR(entry->module),
                pipeline, exit_code))
        {
            return TRUE;
        }
    }

    return FALSE;
}

gchar *
crsh_module_manager_dispatch_output_filter(
    CrshModuleManager *self,
    const gchar       *text,
    gsize              len,
    gsize             *out_len
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(text != NULL, NULL);

    if (out_len != NULL)
        *out_len = 0;

    list = self->hook_lists[CRSH_HOOK_OUTPUT_FILTER];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;
        gchar *result;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        result = crsh_output_filter_filter_output(
                     CRSH_OUTPUT_FILTER(entry->module),
                     text, len, out_len);
        if (result != NULL)
            return result;
    }

    return NULL;
}

gboolean
crsh_module_manager_dispatch_error(
    CrshModuleManager *self,
    gpointer           pipeline,
    const GError      *error,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[CRSH_HOOK_ERROR];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The error hook interface is not yet defined.  When it is,
         * this will call the interface vfunc.  For now the hook list
         * will always be empty since no module can implement an
         * interface that does not exist.
         */
    }

    return FALSE;
}

gboolean
crsh_module_manager_dispatch_signal(
    CrshModuleManager *self,
    gint               signum
){
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), FALSE);

    list = self->hook_lists[CRSH_HOOK_SIGNAL];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The signal hook interface is not yet defined.  When it is,
         * this will call the interface vfunc.  For now the hook list
         * will always be empty since no module can implement an
         * interface that does not exist.
         */
    }

    return FALSE;
}

/* --- hook dispatch: non-consumable (accumulating) --- */

GPtrArray *
crsh_module_manager_dispatch_prompt(
    CrshModuleManager *self,
    gpointer           shell
){
    GPtrArray *segments;
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);

    segments = g_ptr_array_new_with_free_func(g_free);

    list = self->hook_lists[CRSH_HOOK_PROMPT];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;
        gchar *segment;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        segment = crsh_prompt_provider_render_prompt(
                      CRSH_PROMPT_PROVIDER(entry->module), shell);
        if (segment != NULL)
            g_ptr_array_add(segments, segment);
    }

    return segments;
}

GPtrArray *
crsh_module_manager_dispatch_completion(
    CrshModuleManager *self,
    const gchar       *line,
    guint              cursor_pos
){
    GPtrArray *merged;
    GPtrArray *list;
    guint i;

    g_return_val_if_fail(CRSH_IS_MODULE_MANAGER(self), NULL);
    g_return_val_if_fail(line != NULL, NULL);

    merged = NULL;

    list = self->hook_lists[CRSH_HOOK_COMPLETION];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;
        GPtrArray *completions;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        completions = crsh_completion_provider_complete(
                          CRSH_COMPLETION_PROVIDER(entry->module),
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
crsh_module_manager_dispatch_directory_changed(
    CrshModuleManager *self,
    const gchar       *old_path,
    const gchar       *new_path
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_DIRECTORY_CHANGED];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        crsh_directory_hook_on_directory_changed(
            CRSH_DIRECTORY_HOOK(entry->module), old_path, new_path);
    }
}

void
crsh_module_manager_dispatch_variable_changed(
    CrshModuleManager *self,
    const gchar       *name,
    const gchar       *old_value,
    const gchar       *new_value
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_VARIABLE_CHANGED];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        crsh_variable_hook_on_variable_changed(
            CRSH_VARIABLE_HOOK(entry->module), name, old_value, new_value);
    }
}

void
crsh_module_manager_dispatch_job_started(
    CrshModuleManager *self,
    gpointer           job
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_JOB_STARTED];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        crsh_job_hook_on_job_started(
            CRSH_JOB_HOOK(entry->module), job);
    }
}

void
crsh_module_manager_dispatch_job_finished(
    CrshModuleManager *self,
    gpointer           job,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_JOB_FINISHED];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        crsh_job_hook_on_job_finished(
            CRSH_JOB_HOOK(entry->module), job, exit_code);
    }
}

void
crsh_module_manager_dispatch_job_stopped(
    CrshModuleManager *self,
    gpointer           job
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_JOB_STOPPED];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        crsh_job_hook_on_job_stopped(
            CRSH_JOB_HOOK(entry->module), job);
    }
}

void
crsh_module_manager_dispatch_pipeline_stage_started(
    CrshModuleManager *self,
    gpointer           pipeline,
    guint              stage_index
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_PIPELINE_STAGE];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The pipeline stage interface is not yet defined.  When it is,
         * this will call the on_stage_started vfunc.
         */
        (void)pipeline;
        (void)stage_index;
    }
}

void
crsh_module_manager_dispatch_pipeline_stage_completed(
    CrshModuleManager *self,
    gpointer           pipeline,
    guint              stage_index,
    gint               exit_code
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_PIPELINE_STAGE];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The pipeline stage interface is not yet defined.  When it is,
         * this will call the on_stage_completed vfunc.
         */
        (void)pipeline;
        (void)stage_index;
        (void)exit_code;
    }
}

void
crsh_module_manager_dispatch_startup(
    CrshModuleManager *self,
    gpointer           shell
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_STARTUP];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The lifecycle interface is not yet defined.  When it is,
         * this will call the on_startup vfunc.
         */
        (void)shell;
    }
}

void
crsh_module_manager_dispatch_shutdown(
    CrshModuleManager *self,
    gpointer           shell
){
    GPtrArray *list;
    guint i;

    g_return_if_fail(CRSH_IS_MODULE_MANAGER(self));

    list = self->hook_lists[CRSH_HOOK_SHUTDOWN];
    for (i = 0; i < list->len; i++)
    {
        CrshHookEntry *entry;

        entry = (CrshHookEntry *)g_ptr_array_index(list, i);
        if (!crsh_module_is_active(entry->module))
            continue;

        /*
         * The lifecycle interface is not yet defined.  When it is,
         * this will call the on_shutdown vfunc.
         */
        (void)shell;
    }
}

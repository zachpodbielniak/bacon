/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module.h - Abstract base class for all shell modules */

#ifndef CRSH_MODULE_H
#define CRSH_MODULE_H

#if !defined(CRSH_INSIDE) && !defined(CRSH_COMPILATION)
#error "Only <crsh.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define CRSH_TYPE_MODULE (crsh_module_get_type())

G_DECLARE_DERIVABLE_TYPE(CrshModule, crsh_module, CRSH, MODULE, GObject)

/**
 * CrshModulePriority:
 * @CRSH_MODULE_PRIORITY_FIRST: Run before all other modules.
 * @CRSH_MODULE_PRIORITY_HIGH: Run early in the hook chain.
 * @CRSH_MODULE_PRIORITY_NORMAL: Default priority.
 * @CRSH_MODULE_PRIORITY_LOW: Run late in the hook chain.
 * @CRSH_MODULE_PRIORITY_LAST: Run after all other modules.
 *
 * Well-known priority values for module ordering.  Lower numeric
 * values run first.  Modules may use any integer, but these
 * constants cover the most common cases.
 */
typedef enum
{
    CRSH_MODULE_PRIORITY_FIRST  = -1000,
    CRSH_MODULE_PRIORITY_HIGH   = -500,
    CRSH_MODULE_PRIORITY_NORMAL = 0,
    CRSH_MODULE_PRIORITY_LOW    = 500,
    CRSH_MODULE_PRIORITY_LAST   = 1000
} CrshModulePriority;

/**
 * CrshModuleClass:
 * @parent_class: the parent class
 * @activate: called when the module is activated; return %TRUE on
 *            success, %FALSE on failure
 * @deactivate: called when the module is deactivated
 * @get_name: return the module's human-readable name
 * @get_description: return a short description of the module
 * @configure: apply a configuration blob to the module
 * @padding: reserved for future virtual methods
 *
 * The virtual function table for #CrshModule.  Subclasses override
 * these to provide module-specific behaviour.
 */
struct _CrshModuleClass
{
    GObjectClass parent_class;

    /* virtual methods */
    gboolean     (*activate)        (CrshModule *self);
    void         (*deactivate)      (CrshModule *self);
    const gchar *(*get_name)        (CrshModule *self);
    const gchar *(*get_description) (CrshModule *self);
    void         (*configure)       (CrshModule *self,
                                     gpointer    config);

    /*< private >*/
    gpointer padding[7];
};

/**
 * crsh_module_activate:
 * @self: a #CrshModule
 *
 * Activates the module, making it eligible to receive hook
 * dispatches.  Subclasses should acquire any resources they
 * need in their activate() override.
 *
 * Returns: %TRUE if the module was activated successfully
 */
gboolean crsh_module_activate (CrshModule *self);

/**
 * crsh_module_deactivate:
 * @self: a #CrshModule
 *
 * Deactivates the module.  While deactivated the module will
 * be skipped during hook dispatch.  Subclasses should release
 * non-essential resources in their deactivate() override.
 */
void crsh_module_deactivate (CrshModule *self);

/**
 * crsh_module_get_name:
 * @self: a #CrshModule
 *
 * Returns the module's canonical name.
 *
 * Returns: (transfer none): the module name
 */
const gchar *crsh_module_get_name (CrshModule *self);

/**
 * crsh_module_get_description:
 * @self: a #CrshModule
 *
 * Returns a short human-readable description of what the
 * module does.
 *
 * Returns: (transfer none): the description string
 */
const gchar *crsh_module_get_description (CrshModule *self);

/**
 * crsh_module_configure:
 * @self: a #CrshModule
 * @config: (nullable): an opaque configuration blob, or %NULL to
 *          reset to defaults
 *
 * Passes a configuration object to the module.  The exact type
 * of @config is module-specific; the module manager simply
 * forwards whatever the shell configuration layer provides.
 */
void crsh_module_configure (CrshModule *self,
                            gpointer    config);

/**
 * crsh_module_get_priority:
 * @self: a #CrshModule
 *
 * Returns the module's dispatch priority.  Lower values run
 * first.
 *
 * Returns: the priority value
 */
gint crsh_module_get_priority (CrshModule *self);

/**
 * crsh_module_set_priority:
 * @self: a #CrshModule
 * @priority: the new priority value (lower = runs first)
 *
 * Sets the module's dispatch priority.  This should be called
 * before the module is registered with the manager; changing
 * priority on a registered module requires re-sorting the
 * hook lists.
 */
void crsh_module_set_priority (CrshModule *self,
                               gint        priority);

/**
 * crsh_module_is_active:
 * @self: a #CrshModule
 *
 * Returns whether the module is currently active.
 *
 * Returns: %TRUE if the module is active
 */
gboolean crsh_module_is_active (CrshModule *self);

G_END_DECLS

#endif /* CRSH_MODULE_H */

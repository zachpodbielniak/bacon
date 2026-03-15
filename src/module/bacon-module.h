/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module.h - Abstract base class for all shell modules */

#ifndef BACON_MODULE_H
#define BACON_MODULE_H

#if !defined(BACON_INSIDE) && !defined(BACON_COMPILATION)
#error "Only <bacon.h> can be included directly."
#endif

#include <glib-object.h>

G_BEGIN_DECLS

#define BACON_TYPE_MODULE (bacon_module_get_type())

G_DECLARE_DERIVABLE_TYPE(BaconModule, bacon_module, BACON, MODULE, GObject)

/**
 * BaconModulePriority:
 * @BACON_MODULE_PRIORITY_FIRST: Run before all other modules.
 * @BACON_MODULE_PRIORITY_HIGH: Run early in the hook chain.
 * @BACON_MODULE_PRIORITY_NORMAL: Default priority.
 * @BACON_MODULE_PRIORITY_LOW: Run late in the hook chain.
 * @BACON_MODULE_PRIORITY_LAST: Run after all other modules.
 *
 * Well-known priority values for module ordering.  Lower numeric
 * values run first.  Modules may use any integer, but these
 * constants cover the most common cases.
 */
typedef enum
{
    BACON_MODULE_PRIORITY_FIRST  = -1000,
    BACON_MODULE_PRIORITY_HIGH   = -500,
    BACON_MODULE_PRIORITY_NORMAL = 0,
    BACON_MODULE_PRIORITY_LOW    = 500,
    BACON_MODULE_PRIORITY_LAST   = 1000
} BaconModulePriority;

/**
 * BaconModuleClass:
 * @parent_class: the parent class
 * @activate: called when the module is activated; return %TRUE on
 *            success, %FALSE on failure
 * @deactivate: called when the module is deactivated
 * @get_name: return the module's human-readable name
 * @get_description: return a short description of the module
 * @configure: apply a configuration blob to the module
 * @padding: reserved for future virtual methods
 *
 * The virtual function table for #BaconModule.  Subclasses override
 * these to provide module-specific behaviour.
 */
struct _BaconModuleClass
{
    GObjectClass parent_class;

    /* virtual methods */
    gboolean     (*activate)        (BaconModule *self);
    void         (*deactivate)      (BaconModule *self);
    const gchar *(*get_name)        (BaconModule *self);
    const gchar *(*get_description) (BaconModule *self);
    void         (*configure)       (BaconModule *self,
                                     gpointer    config);

    /*< private >*/
    gpointer padding[7];
};

/**
 * bacon_module_activate:
 * @self: a #BaconModule
 *
 * Activates the module, making it eligible to receive hook
 * dispatches.  Subclasses should acquire any resources they
 * need in their activate() override.
 *
 * Returns: %TRUE if the module was activated successfully
 */
gboolean bacon_module_activate (BaconModule *self);

/**
 * bacon_module_deactivate:
 * @self: a #BaconModule
 *
 * Deactivates the module.  While deactivated the module will
 * be skipped during hook dispatch.  Subclasses should release
 * non-essential resources in their deactivate() override.
 */
void bacon_module_deactivate (BaconModule *self);

/**
 * bacon_module_get_name:
 * @self: a #BaconModule
 *
 * Returns the module's canonical name.
 *
 * Returns: (transfer none): the module name
 */
const gchar *bacon_module_get_name (BaconModule *self);

/**
 * bacon_module_get_description:
 * @self: a #BaconModule
 *
 * Returns a short human-readable description of what the
 * module does.
 *
 * Returns: (transfer none): the description string
 */
const gchar *bacon_module_get_description (BaconModule *self);

/**
 * bacon_module_configure:
 * @self: a #BaconModule
 * @config: (nullable): an opaque configuration blob, or %NULL to
 *          reset to defaults
 *
 * Passes a configuration object to the module.  The exact type
 * of @config is module-specific; the module manager simply
 * forwards whatever the shell configuration layer provides.
 */
void bacon_module_configure (BaconModule *self,
                            gpointer    config);

/**
 * bacon_module_get_priority:
 * @self: a #BaconModule
 *
 * Returns the module's dispatch priority.  Lower values run
 * first.
 *
 * Returns: the priority value
 */
gint bacon_module_get_priority (BaconModule *self);

/**
 * bacon_module_set_priority:
 * @self: a #BaconModule
 * @priority: the new priority value (lower = runs first)
 *
 * Sets the module's dispatch priority.  This should be called
 * before the module is registered with the manager; changing
 * priority on a registered module requires re-sorting the
 * hook lists.
 */
void bacon_module_set_priority (BaconModule *self,
                               gint        priority);

/**
 * bacon_module_is_active:
 * @self: a #BaconModule
 *
 * Returns whether the module is currently active.
 *
 * Returns: %TRUE if the module is active
 */
gboolean bacon_module_is_active (BaconModule *self);

G_END_DECLS

#endif /* BACON_MODULE_H */

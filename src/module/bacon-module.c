/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* bacon-module.c - BaconModule abstract base class implementation */

#define BACON_COMPILATION
#include "bacon-module.h"

/**
 * SECTION:bacon-module
 * @title: BaconModule
 * @short_description: Abstract base class for shell modules
 *
 * #BaconModule is the abstract base class for all loadable shell
 * modules.  It provides the lifecycle contract (activate/deactivate),
 * metadata accessors (name, description), configuration, and
 * priority-based ordering for hook dispatch.
 *
 * Concrete modules subclass #BaconModule and implement one or more
 * hook interfaces (e.g. #BaconInputFilter, #BaconPromptProvider).
 * The #BaconModuleManager auto-detects which interfaces a module
 * implements and registers it for the appropriate hook chains.
 *
 * Modules are loaded as shared libraries via GModule and registered
 * with the module manager.  The priority property controls the
 * order in which modules receive hook calls — lower values run
 * first.
 */

/* --- private data --- */

typedef struct
{
    gboolean active;
    gint     priority;
} BaconModulePrivate;

/* --- property ids --- */

enum
{
    PROP_0,
    PROP_PRIORITY,
    PROP_ACTIVE,
    N_PROPERTIES
};

static GParamSpec *properties[N_PROPERTIES] = { NULL, };

/* --- GObject boilerplate --- */

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE(BaconModule, bacon_module, G_TYPE_OBJECT)

/* --- default vfunc implementations --- */

static gboolean
bacon_module_real_activate(
    BaconModule *self
){
    (void)self;
    return TRUE;
}

static void
bacon_module_real_deactivate(
    BaconModule *self
){
    (void)self;
}

static const gchar *
bacon_module_real_get_name(
    BaconModule *self
){
    (void)self;
    return "unnamed-module";
}

static const gchar *
bacon_module_real_get_description(
    BaconModule *self
){
    (void)self;
    return "";
}

static void
bacon_module_real_configure(
    BaconModule *self,
    gpointer    config
){
    (void)self;
    (void)config;
}

/* --- GObject property accessors --- */

static void
bacon_module_get_property(
    GObject    *object,
    guint       prop_id,
    GValue     *value,
    GParamSpec *pspec
){
    BaconModulePrivate *priv;

    priv = bacon_module_get_instance_private(BACON_MODULE(object));

    switch (prop_id)
    {
    case PROP_PRIORITY:
        g_value_set_int(value, priv->priority);
        break;
    case PROP_ACTIVE:
        g_value_set_boolean(value, priv->active);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void
bacon_module_set_property(
    GObject      *object,
    guint         prop_id,
    const GValue *value,
    GParamSpec   *pspec
){
    BaconModulePrivate *priv;

    priv = bacon_module_get_instance_private(BACON_MODULE(object));

    switch (prop_id)
    {
    case PROP_PRIORITY:
        priv->priority = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

/* --- class and instance init --- */

static void
bacon_module_class_init(
    BaconModuleClass *klass
){
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->get_property = bacon_module_get_property;
    object_class->set_property = bacon_module_set_property;

    /* default vfunc implementations */
    klass->activate        = bacon_module_real_activate;
    klass->deactivate      = bacon_module_real_deactivate;
    klass->get_name        = bacon_module_real_get_name;
    klass->get_description = bacon_module_real_get_description;
    klass->configure       = bacon_module_real_configure;

    /**
     * BaconModule:priority:
     *
     * The dispatch priority of this module.  Lower values cause the
     * module to run earlier in the hook chain.  The default is
     * %BACON_MODULE_PRIORITY_NORMAL (0).
     */
    properties[PROP_PRIORITY] =
        g_param_spec_int("priority",
                         "Priority",
                         "Dispatch priority (lower runs first)",
                         G_MININT, G_MAXINT,
                         BACON_MODULE_PRIORITY_NORMAL,
                         G_PARAM_READWRITE |
                         G_PARAM_CONSTRUCT |
                         G_PARAM_STATIC_STRINGS);

    /**
     * BaconModule:active:
     *
     * Whether this module is currently active.  Inactive modules
     * are skipped during hook dispatch.  This property is read-only;
     * use bacon_module_activate() and bacon_module_deactivate() to
     * change it.
     */
    properties[PROP_ACTIVE] =
        g_param_spec_boolean("active",
                             "Active",
                             "Whether the module is active",
                             FALSE,
                             G_PARAM_READABLE |
                             G_PARAM_STATIC_STRINGS);

    g_object_class_install_properties(object_class, N_PROPERTIES, properties);
}

static void
bacon_module_init(
    BaconModule *self
){
    BaconModulePrivate *priv;

    priv = bacon_module_get_instance_private(self);
    priv->active   = FALSE;
    priv->priority = BACON_MODULE_PRIORITY_NORMAL;
}

/* --- public API --- */

gboolean
bacon_module_activate(
    BaconModule *self
){
    BaconModulePrivate *priv;
    BaconModuleClass *klass;
    gboolean result;

    g_return_val_if_fail(BACON_IS_MODULE(self), FALSE);

    priv = bacon_module_get_instance_private(self);

    if (priv->active)
        return TRUE;

    klass = BACON_MODULE_GET_CLASS(self);
    g_return_val_if_fail(klass->activate != NULL, FALSE);

    result = klass->activate(self);
    if (result)
    {
        priv->active = TRUE;
        g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_ACTIVE]);
    }

    return result;
}

void
bacon_module_deactivate(
    BaconModule *self
){
    BaconModulePrivate *priv;
    BaconModuleClass *klass;

    g_return_if_fail(BACON_IS_MODULE(self));

    priv = bacon_module_get_instance_private(self);

    if (!priv->active)
        return;

    klass = BACON_MODULE_GET_CLASS(self);
    if (klass->deactivate != NULL)
        klass->deactivate(self);

    priv->active = FALSE;
    g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_ACTIVE]);
}

const gchar *
bacon_module_get_name(
    BaconModule *self
){
    BaconModuleClass *klass;

    g_return_val_if_fail(BACON_IS_MODULE(self), NULL);

    klass = BACON_MODULE_GET_CLASS(self);
    g_return_val_if_fail(klass->get_name != NULL, NULL);

    return klass->get_name(self);
}

const gchar *
bacon_module_get_description(
    BaconModule *self
){
    BaconModuleClass *klass;

    g_return_val_if_fail(BACON_IS_MODULE(self), NULL);

    klass = BACON_MODULE_GET_CLASS(self);
    g_return_val_if_fail(klass->get_description != NULL, NULL);

    return klass->get_description(self);
}

void
bacon_module_configure(
    BaconModule *self,
    gpointer    config
){
    BaconModuleClass *klass;

    g_return_if_fail(BACON_IS_MODULE(self));

    klass = BACON_MODULE_GET_CLASS(self);
    if (klass->configure != NULL)
        klass->configure(self, config);
}

gint
bacon_module_get_priority(
    BaconModule *self
){
    BaconModulePrivate *priv;

    g_return_val_if_fail(BACON_IS_MODULE(self), BACON_MODULE_PRIORITY_NORMAL);

    priv = bacon_module_get_instance_private(self);
    return priv->priority;
}

void
bacon_module_set_priority(
    BaconModule *self,
    gint        priority
){
    BaconModulePrivate *priv;

    g_return_if_fail(BACON_IS_MODULE(self));

    priv = bacon_module_get_instance_private(self);

    if (priv->priority != priority)
    {
        priv->priority = priority;
        g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_PRIORITY]);
    }
}

gboolean
bacon_module_is_active(
    BaconModule *self
){
    BaconModulePrivate *priv;

    g_return_val_if_fail(BACON_IS_MODULE(self), FALSE);

    priv = bacon_module_get_instance_private(self);
    return priv->active;
}

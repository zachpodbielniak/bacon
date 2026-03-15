/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* crsh-module.c - CrshModule abstract base class implementation */

#define CRSH_COMPILATION
#include "crsh-module.h"

/**
 * SECTION:crsh-module
 * @title: CrshModule
 * @short_description: Abstract base class for shell modules
 *
 * #CrshModule is the abstract base class for all loadable shell
 * modules.  It provides the lifecycle contract (activate/deactivate),
 * metadata accessors (name, description), configuration, and
 * priority-based ordering for hook dispatch.
 *
 * Concrete modules subclass #CrshModule and implement one or more
 * hook interfaces (e.g. #CrshInputFilter, #CrshPromptProvider).
 * The #CrshModuleManager auto-detects which interfaces a module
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
} CrshModulePrivate;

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

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE(CrshModule, crsh_module, G_TYPE_OBJECT)

/* --- default vfunc implementations --- */

static gboolean
crsh_module_real_activate(
    CrshModule *self
){
    (void)self;
    return TRUE;
}

static void
crsh_module_real_deactivate(
    CrshModule *self
){
    (void)self;
}

static const gchar *
crsh_module_real_get_name(
    CrshModule *self
){
    (void)self;
    return "unnamed-module";
}

static const gchar *
crsh_module_real_get_description(
    CrshModule *self
){
    (void)self;
    return "";
}

static void
crsh_module_real_configure(
    CrshModule *self,
    gpointer    config
){
    (void)self;
    (void)config;
}

/* --- GObject property accessors --- */

static void
crsh_module_get_property(
    GObject    *object,
    guint       prop_id,
    GValue     *value,
    GParamSpec *pspec
){
    CrshModulePrivate *priv;

    priv = crsh_module_get_instance_private(CRSH_MODULE(object));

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
crsh_module_set_property(
    GObject      *object,
    guint         prop_id,
    const GValue *value,
    GParamSpec   *pspec
){
    CrshModulePrivate *priv;

    priv = crsh_module_get_instance_private(CRSH_MODULE(object));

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
crsh_module_class_init(
    CrshModuleClass *klass
){
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS(klass);
    object_class->get_property = crsh_module_get_property;
    object_class->set_property = crsh_module_set_property;

    /* default vfunc implementations */
    klass->activate        = crsh_module_real_activate;
    klass->deactivate      = crsh_module_real_deactivate;
    klass->get_name        = crsh_module_real_get_name;
    klass->get_description = crsh_module_real_get_description;
    klass->configure       = crsh_module_real_configure;

    /**
     * CrshModule:priority:
     *
     * The dispatch priority of this module.  Lower values cause the
     * module to run earlier in the hook chain.  The default is
     * %CRSH_MODULE_PRIORITY_NORMAL (0).
     */
    properties[PROP_PRIORITY] =
        g_param_spec_int("priority",
                         "Priority",
                         "Dispatch priority (lower runs first)",
                         G_MININT, G_MAXINT,
                         CRSH_MODULE_PRIORITY_NORMAL,
                         G_PARAM_READWRITE |
                         G_PARAM_CONSTRUCT |
                         G_PARAM_STATIC_STRINGS);

    /**
     * CrshModule:active:
     *
     * Whether this module is currently active.  Inactive modules
     * are skipped during hook dispatch.  This property is read-only;
     * use crsh_module_activate() and crsh_module_deactivate() to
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
crsh_module_init(
    CrshModule *self
){
    CrshModulePrivate *priv;

    priv = crsh_module_get_instance_private(self);
    priv->active   = FALSE;
    priv->priority = CRSH_MODULE_PRIORITY_NORMAL;
}

/* --- public API --- */

gboolean
crsh_module_activate(
    CrshModule *self
){
    CrshModulePrivate *priv;
    CrshModuleClass *klass;
    gboolean result;

    g_return_val_if_fail(CRSH_IS_MODULE(self), FALSE);

    priv = crsh_module_get_instance_private(self);

    if (priv->active)
        return TRUE;

    klass = CRSH_MODULE_GET_CLASS(self);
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
crsh_module_deactivate(
    CrshModule *self
){
    CrshModulePrivate *priv;
    CrshModuleClass *klass;

    g_return_if_fail(CRSH_IS_MODULE(self));

    priv = crsh_module_get_instance_private(self);

    if (!priv->active)
        return;

    klass = CRSH_MODULE_GET_CLASS(self);
    if (klass->deactivate != NULL)
        klass->deactivate(self);

    priv->active = FALSE;
    g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_ACTIVE]);
}

const gchar *
crsh_module_get_name(
    CrshModule *self
){
    CrshModuleClass *klass;

    g_return_val_if_fail(CRSH_IS_MODULE(self), NULL);

    klass = CRSH_MODULE_GET_CLASS(self);
    g_return_val_if_fail(klass->get_name != NULL, NULL);

    return klass->get_name(self);
}

const gchar *
crsh_module_get_description(
    CrshModule *self
){
    CrshModuleClass *klass;

    g_return_val_if_fail(CRSH_IS_MODULE(self), NULL);

    klass = CRSH_MODULE_GET_CLASS(self);
    g_return_val_if_fail(klass->get_description != NULL, NULL);

    return klass->get_description(self);
}

void
crsh_module_configure(
    CrshModule *self,
    gpointer    config
){
    CrshModuleClass *klass;

    g_return_if_fail(CRSH_IS_MODULE(self));

    klass = CRSH_MODULE_GET_CLASS(self);
    if (klass->configure != NULL)
        klass->configure(self, config);
}

gint
crsh_module_get_priority(
    CrshModule *self
){
    CrshModulePrivate *priv;

    g_return_val_if_fail(CRSH_IS_MODULE(self), CRSH_MODULE_PRIORITY_NORMAL);

    priv = crsh_module_get_instance_private(self);
    return priv->priority;
}

void
crsh_module_set_priority(
    CrshModule *self,
    gint        priority
){
    CrshModulePrivate *priv;

    g_return_if_fail(CRSH_IS_MODULE(self));

    priv = crsh_module_get_instance_private(self);

    if (priv->priority != priority)
    {
        priv->priority = priority;
        g_object_notify_by_pspec(G_OBJECT(self), properties[PROP_PRIORITY]);
    }
}

gboolean
crsh_module_is_active(
    CrshModule *self
){
    CrshModulePrivate *priv;

    g_return_val_if_fail(CRSH_IS_MODULE(self), FALSE);

    priv = crsh_module_get_instance_private(self);
    return priv->active;
}

/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-module.c - Tests for the module system */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>

#include "../src/module/bacon-module.h"
#include "../src/module/bacon-module-info.h"
#include "../src/interfaces/bacon-executable.h"
#include "../src/interfaces/bacon-input-filter.h"
#include "../src/interfaces/bacon-directory-hook.h"

/*
 * We test the module system by creating an inline concrete module
 * subclass and exercising module lifecycle, priority, and interface
 * detection.
 *
 * Since BaconModuleManager is not yet implemented as a standalone
 * file, we test the module manager concept via a lightweight
 * in-test manager that registers and sorts modules.
 */

/* --- Inline test module: TestModule --- */

#define TEST_TYPE_MODULE (test_module_get_type())

G_DECLARE_FINAL_TYPE(TestModule, test_module, TEST, MODULE, BaconModule)

struct _TestModule
{
    BaconModule  parent_instance;
    gboolean    activated;
    gboolean    deactivated;
};

static gboolean
test_module_activate(BaconModule *module)
{
    TestModule *self;

    self = TEST_MODULE(module);
    self->activated = TRUE;
    return TRUE;
}

static void
test_module_deactivate(BaconModule *module)
{
    TestModule *self;

    self = TEST_MODULE(module);
    self->deactivated = TRUE;
}

static const gchar *
test_module_get_name(BaconModule *module)
{
    (void)module;
    return "test-module";
}

static const gchar *
test_module_get_description(BaconModule *module)
{
    (void)module;
    return "A test module for unit testing";
}

G_DEFINE_FINAL_TYPE(TestModule, test_module, BACON_TYPE_MODULE)

static void
test_module_class_init(TestModuleClass *klass)
{
    BaconModuleClass *mod_class;

    mod_class = BACON_MODULE_CLASS(klass);
    mod_class->activate        = test_module_activate;
    mod_class->deactivate      = test_module_deactivate;
    mod_class->get_name        = test_module_get_name;
    mod_class->get_description = test_module_get_description;
}

static void
test_module_init(TestModule *self)
{
    self->activated   = FALSE;
    self->deactivated = FALSE;
}

/* --- Second module with input filter interface for interface detection --- */

#define TEST_TYPE_FILTER_MODULE (test_filter_module_get_type())

G_DECLARE_FINAL_TYPE(TestFilterModule, test_filter_module, TEST, FILTER_MODULE, BaconModule)

struct _TestFilterModule
{
    BaconModule parent_instance;
};

static gchar *
test_filter_module_filter_input(BaconInputFilter *self,
                                const gchar     *text,
                                gsize            len,
                                gsize           *out_len)
{
    (void)self;
    (void)len;
    if (out_len != NULL)
        *out_len = strlen(text);
    return g_strdup(text);
}

static void
test_filter_module_input_filter_iface_init(BaconInputFilterInterface *iface)
{
    iface->filter_input = test_filter_module_filter_input;
}

static const gchar *
test_filter_module_get_name(BaconModule *module)
{
    (void)module;
    return "test-filter-module";
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestFilterModule, test_filter_module, BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_INPUT_FILTER,
                          test_filter_module_input_filter_iface_init))

static void
test_filter_module_class_init(TestFilterModuleClass *klass)
{
    BaconModuleClass *mod_class;

    mod_class = BACON_MODULE_CLASS(klass);
    mod_class->get_name = test_filter_module_get_name;
}

static void
test_filter_module_init(TestFilterModule *self)
{
    (void)self;
}

/* --- Lightweight module manager for testing --- */

typedef struct {
    GPtrArray *modules;
} TestModuleManager;

static TestModuleManager *
test_module_manager_new(void)
{
    TestModuleManager *mgr;

    mgr = g_new0(TestModuleManager, 1);
    mgr->modules = g_ptr_array_new_with_free_func(g_object_unref);
    return mgr;
}

static void
test_module_manager_free(TestModuleManager *mgr)
{
    g_ptr_array_unref(mgr->modules);
    g_free(mgr);
}

static void
test_module_manager_register(TestModuleManager *mgr, BaconModule *module)
{
    g_ptr_array_add(mgr->modules, g_object_ref(module));
}

static gint
compare_module_priority(gconstpointer a, gconstpointer b)
{
    BaconModule * const *ma = a;
    BaconModule * const *mb = b;

    return bacon_module_get_priority(*ma) - bacon_module_get_priority(*mb);
}

static void
test_module_manager_sort(TestModuleManager *mgr)
{
    g_ptr_array_sort(mgr->modules, compare_module_priority);
}

/* --- Test cases --- */

static void
test_module_manager_creation(void)
{
    TestModuleManager *mgr;

    mgr = test_module_manager_new();
    g_assert_nonnull(mgr);
    g_assert_cmpuint(mgr->modules->len, ==, 0);

    test_module_manager_free(mgr);
}

static void
test_module_register(void)
{
    TestModuleManager *mgr;
    TestModule *mod;

    mgr = test_module_manager_new();
    mod = g_object_new(TEST_TYPE_MODULE, NULL);

    test_module_manager_register(mgr, BACON_MODULE(mod));
    g_assert_cmpuint(mgr->modules->len, ==, 1);

    {
        BaconModule *registered;

        registered = g_ptr_array_index(mgr->modules, 0);
        g_assert_cmpstr(bacon_module_get_name(registered), ==, "test-module");
    }

    g_object_unref(mod);
    test_module_manager_free(mgr);
}

static void
test_module_priority(void)
{
    TestModuleManager *mgr;
    TestModule *low_mod;
    TestModule *high_mod;
    TestModule *normal_mod;

    mgr = test_module_manager_new();

    low_mod = g_object_new(TEST_TYPE_MODULE, "priority", 100, NULL);
    high_mod = g_object_new(TEST_TYPE_MODULE, "priority", -100, NULL);
    normal_mod = g_object_new(TEST_TYPE_MODULE, "priority", 0, NULL);

    /* Register in wrong order */
    test_module_manager_register(mgr, BACON_MODULE(low_mod));
    test_module_manager_register(mgr, BACON_MODULE(normal_mod));
    test_module_manager_register(mgr, BACON_MODULE(high_mod));

    /* Sort by priority */
    test_module_manager_sort(mgr);

    /* Verify order: high (-100), normal (0), low (100) */
    {
        BaconModule *first;
        BaconModule *second;
        BaconModule *third;

        first = g_ptr_array_index(mgr->modules, 0);
        second = g_ptr_array_index(mgr->modules, 1);
        third = g_ptr_array_index(mgr->modules, 2);

        g_assert_cmpint(bacon_module_get_priority(first), ==, -100);
        g_assert_cmpint(bacon_module_get_priority(second), ==, 0);
        g_assert_cmpint(bacon_module_get_priority(third), ==, 100);
    }

    g_object_unref(low_mod);
    g_object_unref(high_mod);
    g_object_unref(normal_mod);
    test_module_manager_free(mgr);
}

static void
test_module_interface_detection(void)
{
    TestFilterModule *filter_mod;
    TestModule *plain_mod;

    filter_mod = g_object_new(TEST_TYPE_FILTER_MODULE, NULL);
    plain_mod = g_object_new(TEST_TYPE_MODULE, NULL);

    /* Filter module implements BaconInputFilter */
    g_assert_true(BACON_IS_INPUT_FILTER(filter_mod));

    /* Plain module does not */
    g_assert_false(BACON_IS_INPUT_FILTER(plain_mod));

    /* Both are BaconModule */
    g_assert_true(BACON_IS_MODULE(filter_mod));
    g_assert_true(BACON_IS_MODULE(plain_mod));

    g_object_unref(filter_mod);
    g_object_unref(plain_mod);
}

static void
test_module_activate_deactivate(void)
{
    TestModule *mod;

    mod = g_object_new(TEST_TYPE_MODULE, NULL);

    g_assert_false(bacon_module_is_active(BACON_MODULE(mod)));
    g_assert_false(mod->activated);
    g_assert_false(mod->deactivated);

    /* Activate */
    g_assert_true(bacon_module_activate(BACON_MODULE(mod)));
    g_assert_true(bacon_module_is_active(BACON_MODULE(mod)));
    g_assert_true(mod->activated);

    /* Activate again (should be a no-op) */
    g_assert_true(bacon_module_activate(BACON_MODULE(mod)));

    /* Deactivate */
    bacon_module_deactivate(BACON_MODULE(mod));
    g_assert_false(bacon_module_is_active(BACON_MODULE(mod)));
    g_assert_true(mod->deactivated);

    /* Deactivate again (should be a no-op) */
    bacon_module_deactivate(BACON_MODULE(mod));

    g_object_unref(mod);
}

static void
test_module_dispatch_bell_equivalent(void)
{
    /*
     * Test that we can iterate modules and call hooks.
     * This simulates what the module manager does during dispatch.
     */
    TestModuleManager *mgr;
    TestModule *mod1;
    TestModule *mod2;
    guint i;
    gint activated_count = 0;

    mgr = test_module_manager_new();
    mod1 = g_object_new(TEST_TYPE_MODULE, NULL);
    mod2 = g_object_new(TEST_TYPE_MODULE, NULL);

    test_module_manager_register(mgr, BACON_MODULE(mod1));
    test_module_manager_register(mgr, BACON_MODULE(mod2));

    /* Activate all modules */
    for (i = 0; i < mgr->modules->len; i++) {
        BaconModule *mod;

        mod = g_ptr_array_index(mgr->modules, i);
        bacon_module_activate(mod);
    }

    /* Iterate and count active modules (simulating dispatch) */
    for (i = 0; i < mgr->modules->len; i++) {
        BaconModule *mod;

        mod = g_ptr_array_index(mgr->modules, i);
        if (bacon_module_is_active(mod)) {
            activated_count++;
        }
    }

    g_assert_cmpint(activated_count, ==, 2);

    g_object_unref(mod1);
    g_object_unref(mod2);
    test_module_manager_free(mgr);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/module/manager-new",           test_module_manager_creation);
    g_test_add_func("/module/register",              test_module_register);
    g_test_add_func("/module/priority",              test_module_priority);
    g_test_add_func("/module/interface-detection",   test_module_interface_detection);
    g_test_add_func("/module/activate-deactivate",   test_module_activate_deactivate);
    g_test_add_func("/module/dispatch-bell-equivalent", test_module_dispatch_bell_equivalent);

    return g_test_run();
}

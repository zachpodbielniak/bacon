/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-module-dispatch.c - Tests that the module manager actually
 * dispatches to implementing modules across every hook interface.
 *
 * These tests build inline BaconModule subclasses that implement one
 * GInterface each (error handler, signal handler, input filter, prompt
 * provider, variable hook), register them with the real module manager
 * owned by a BaconShell, and assert the vfuncs fire with the right
 * arguments and ordering.  They exist because dispatch_error and
 * dispatch_signal were previously stubbed ("interface not yet
 * defined") even though the interfaces were already shipped.
 */

#define BACON_COMPILATION

#include <glib.h>
#include <glib-object.h>
#include <string.h>

#include "../src/core/bacon-shell.h"
#include "../src/bacon-types.h"
#include "../src/module/bacon-module.h"
#include "../src/module/bacon-module-manager.h"
#include "../src/interfaces/bacon-error-handler.h"
#include "../src/interfaces/bacon-signal-handler.h"
#include "../src/interfaces/bacon-input-filter.h"
#include "../src/interfaces/bacon-prompt-provider.h"
#include "../src/interfaces/bacon-variable-hook.h"
#include "../src/interfaces/bacon-command-interceptor.h"
#include "../src/core/bacon-pipeline.h"
#include "../src/core/bacon-pipeline-stage.h"

/* ---- Shared recording state ---- */

typedef struct {
    gboolean   called;
    gint       last_exit_code;
    gchar     *last_message;
    gboolean   claim;        /* value returned by the vfunc */
    gint       call_order;   /* filled from a global counter */
} ErrorRecord;

typedef struct {
    gboolean called;
    gint     last_signum;
    gboolean claim;
    gint     call_order;
} SignalRecord;

typedef struct {
    gboolean called;
    gchar   *last_text;
} InputRecord;

typedef struct {
    gboolean called;
} PromptRecord;

typedef struct {
    gboolean   called;
    gchar     *last_name;
    gchar     *last_old;
    gchar     *last_new;
} VariableRecord;

static gint g_call_counter = 0;

static void
reset_counter(void)
{
    g_call_counter = 0;
}

/* ---- Test error-handler module ---- */

#define TEST_TYPE_ERROR_MODULE (test_error_module_get_type())

G_DECLARE_FINAL_TYPE(TestErrorModule, test_error_module,
                     TEST, ERROR_MODULE, BaconModule)

struct _TestErrorModule
{
    BaconModule  parent_instance;
    ErrorRecord *record;
    gchar       *name;
};

static gboolean
test_error_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_error_module_get_name(BaconModule *module)
{
    TestErrorModule *self = TEST_ERROR_MODULE(module);
    return self->name != NULL ? self->name : "test-error-module";
}

static gboolean
test_error_module_handle_error(BaconErrorHandler *self,
                               gpointer          pipeline,
                               const GError     *error,
                               gint              exit_code)
{
    TestErrorModule *mod = TEST_ERROR_MODULE(self);

    (void)pipeline;
    mod->record->called = TRUE;
    mod->record->last_exit_code = exit_code;
    g_free(mod->record->last_message);
    mod->record->last_message = g_strdup(error != NULL ? error->message : "");
    mod->record->call_order = ++g_call_counter;
    return mod->record->claim;
}

static void
test_error_module_error_iface_init(BaconErrorHandlerInterface *iface)
{
    iface->handle_error = test_error_module_handle_error;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestErrorModule, test_error_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_ERROR_HANDLER,
                          test_error_module_error_iface_init))

static void
test_error_module_class_init(TestErrorModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    mod_class->activate = test_error_module_activate;
    mod_class->get_name = test_error_module_get_name;
}

static void
test_error_module_init(TestErrorModule *self)
{
    self->name = g_strdup("test-error-module");
}

static TestErrorModule *
test_error_module_new(ErrorRecord *record)
{
    TestErrorModule *mod = g_object_new(TEST_TYPE_ERROR_MODULE, NULL);
    mod->record = record;
    return mod;
}

static TestErrorModule *
test_error_module_new_full(ErrorRecord *record, const gchar *name)
{
    TestErrorModule *mod = test_error_module_new(record);
    g_free(mod->name);
    mod->name = g_strdup(name);
    return mod;
}

/* ---- Test signal-handler module ---- */

#define TEST_TYPE_SIGNAL_MODULE (test_signal_module_get_type())

G_DECLARE_FINAL_TYPE(TestSignalModule, test_signal_module,
                     TEST, SIGNAL_MODULE, BaconModule)

struct _TestSignalModule
{
    BaconModule   parent_instance;
    SignalRecord *record;
    gchar        *name;
};

static gboolean
test_signal_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_signal_module_get_name(BaconModule *module)
{
    TestSignalModule *self = TEST_SIGNAL_MODULE(module);
    return self->name != NULL ? self->name : "test-signal-module";
}

static gboolean
test_signal_module_handle_signal(BaconSignalHandler *self,
                                 gint               signum)
{
    TestSignalModule *mod = TEST_SIGNAL_MODULE(self);

    mod->record->called = TRUE;
    mod->record->last_signum = signum;
    mod->record->call_order = ++g_call_counter;
    return mod->record->claim;
}

static void
test_signal_module_signal_iface_init(BaconSignalHandlerInterface *iface)
{
    iface->handle_signal = test_signal_module_handle_signal;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestSignalModule, test_signal_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_SIGNAL_HANDLER,
                          test_signal_module_signal_iface_init))

static void
test_signal_module_class_init(TestSignalModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    mod_class->activate = test_signal_module_activate;
    mod_class->get_name = test_signal_module_get_name;
}

static void
test_signal_module_init(TestSignalModule *self)
{
    self->name = g_strdup("test-signal-module");
}

static TestSignalModule *
test_signal_module_new(SignalRecord *record)
{
    TestSignalModule *mod = g_object_new(TEST_TYPE_SIGNAL_MODULE, NULL);
    mod->record = record;
    return mod;
}

static TestSignalModule *
test_signal_module_new_full(SignalRecord *record, const gchar *name)
{
    TestSignalModule *mod = test_signal_module_new(record);
    g_free(mod->name);
    mod->name = g_strdup(name);
    return mod;
}

/* ---- Test input-filter module ---- */

#define TEST_TYPE_INPUT_MODULE (test_input_module_get_type())

G_DECLARE_FINAL_TYPE(TestInputModule, test_input_module,
                     TEST, INPUT_MODULE, BaconModule)

struct _TestInputModule
{
    BaconModule  parent_instance;
    InputRecord *record;
};

static gboolean
test_input_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_input_module_get_name(BaconModule *module)
{
    (void)module;
    return "test-input-module";
}

static gchar *
test_input_module_filter_input(BaconInputFilter *self,
                               const gchar     *text,
                               gsize            len,
                               gsize           *out_len)
{
    TestInputModule *mod = TEST_INPUT_MODULE(self);

    (void)len;
    mod->record->called = TRUE;
    g_free(mod->record->last_text);
    mod->record->last_text = g_strdup(text);
    if (out_len != NULL)
        *out_len = strlen(text);
    return g_strdup(text);
}

static void
test_input_module_input_iface_init(BaconInputFilterInterface *iface)
{
    iface->filter_input = test_input_module_filter_input;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestInputModule, test_input_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_INPUT_FILTER,
                          test_input_module_input_iface_init))

static void
test_input_module_class_init(TestInputModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    mod_class->activate = test_input_module_activate;
    mod_class->get_name = test_input_module_get_name;
}

static void
test_input_module_init(TestInputModule *self)
{
    (void)self;
}

static TestInputModule *
test_input_module_new(InputRecord *record)
{
    TestInputModule *mod = g_object_new(TEST_TYPE_INPUT_MODULE, NULL);
    mod->record = record;
    return mod;
}

/* ---- Test prompt-provider module ---- */

#define TEST_TYPE_PROMPT_MODULE (test_prompt_module_get_type())

G_DECLARE_FINAL_TYPE(TestPromptModule, test_prompt_module,
                     TEST, PROMPT_MODULE, BaconModule)

struct _TestPromptModule
{
    BaconModule   parent_instance;
    PromptRecord *record;
    gchar        *name;
};

static gboolean
test_prompt_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_prompt_module_get_name(BaconModule *module)
{
    TestPromptModule *self = TEST_PROMPT_MODULE(module);
    return self->name != NULL ? self->name : "test-prompt-module";
}

static gchar *
test_prompt_module_render_prompt(BaconPromptProvider *self,
                                 gpointer             shell)
{
    TestPromptModule *mod = TEST_PROMPT_MODULE(self);

    (void)shell;
    mod->record->called = TRUE;
    return g_strdup("[test]");
}

static void
test_prompt_module_prompt_iface_init(BaconPromptProviderInterface *iface)
{
    iface->render_prompt = test_prompt_module_render_prompt;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestPromptModule, test_prompt_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PROMPT_PROVIDER,
                          test_prompt_module_prompt_iface_init))

static void
test_prompt_module_class_init(TestPromptModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    mod_class->activate = test_prompt_module_activate;
    mod_class->get_name = test_prompt_module_get_name;
}

static void
test_prompt_module_init(TestPromptModule *self)
{
    self->name = g_strdup("test-prompt-module");
}

static TestPromptModule *
test_prompt_module_new(PromptRecord *record)
{
    TestPromptModule *mod = g_object_new(TEST_TYPE_PROMPT_MODULE, NULL);
    mod->record = record;
    return mod;
}

static TestPromptModule *
test_prompt_module_new_full(PromptRecord *record, const gchar *name)
{
    TestPromptModule *mod = test_prompt_module_new(record);
    g_free(mod->name);
    mod->name = g_strdup(name);
    return mod;
}

/* ---- Test variable-hook module ---- */

#define TEST_TYPE_VARIABLE_MODULE (test_variable_module_get_type())

G_DECLARE_FINAL_TYPE(TestVariableModule, test_variable_module,
                     TEST, VARIABLE_MODULE, BaconModule)

struct _TestVariableModule
{
    BaconModule     parent_instance;
    VariableRecord *record;
};

static gboolean
test_variable_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_variable_module_get_name(BaconModule *module)
{
    (void)module;
    return "test-variable-module";
}

static void
test_variable_module_on_variable_changed(BaconVariableHook *self,
                                         const gchar       *name,
                                         const gchar       *old_value,
                                         const gchar       *new_value)
{
    TestVariableModule *mod = TEST_VARIABLE_MODULE(self);

    mod->record->called = TRUE;
    g_free(mod->record->last_name);
    g_free(mod->record->last_old);
    g_free(mod->record->last_new);
    mod->record->last_name = g_strdup(name);
    mod->record->last_old = g_strdup(old_value != NULL ? old_value : "");
    mod->record->last_new = g_strdup(new_value != NULL ? new_value : "");
}

static void
test_variable_module_variable_iface_init(BaconVariableHookInterface *iface)
{
    iface->on_variable_changed = test_variable_module_on_variable_changed;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestVariableModule, test_variable_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_VARIABLE_HOOK,
                          test_variable_module_variable_iface_init))

static void
test_variable_module_class_init(TestVariableModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    mod_class->activate = test_variable_module_activate;
    mod_class->get_name = test_variable_module_get_name;
}

static void
test_variable_module_init(TestVariableModule *self)
{
    (void)self;
}

static TestVariableModule *
test_variable_module_new(VariableRecord *record)
{
    TestVariableModule *mod = g_object_new(TEST_TYPE_VARIABLE_MODULE, NULL);
    mod->record = record;
    return mod;
}

/* ---- Helpers ---- */


/* ---- Command-interceptor test module ---- */

typedef struct {
    gboolean called;
    gchar   *last_cmd;
    gint     call_order;
} InterceptRecord;

#define TEST_TYPE_INTERCEPT_MODULE (test_intercept_module_get_type())
G_DECLARE_FINAL_TYPE(TestInterceptModule, test_intercept_module,
                     TEST, INTERCEPT_MODULE, BaconModule)

struct _TestInterceptModule
{
    BaconModule      parent_instance;
    InterceptRecord *record;
    gchar           *claim_cmd;
};

static gboolean
test_intercept_module_activate(BaconModule *module)
{
    (void)module;
    return TRUE;
}

static const gchar *
test_intercept_module_get_name(BaconModule *module)
{
    (void)module;
    return "test-intercept-module";
}

static gboolean
test_intercept_module_intercept(BaconCommandInterceptor *self,
                                gpointer                pipeline,
                                gint                   *exit_code)
{
    TestInterceptModule *mod = TEST_INTERCEPT_MODULE(self);
    GPtrArray *stages;
    BaconPipelineStage *stage;
    GPtrArray *argv;
    const gchar *cmd;

    stages = bacon_pipeline_get_stages(BACON_PIPELINE(pipeline));
    if (stages == NULL || stages->len == 0)
        return FALSE;

    stage = g_ptr_array_index(stages, 0);
    argv = bacon_pipeline_stage_get_argv(stage);
    if (argv == NULL || argv->len == 0)
        return FALSE;

    cmd = g_ptr_array_index(argv, 0);
    if (g_strcmp0(cmd, mod->claim_cmd) != 0)
        return FALSE;

    mod->record->called = TRUE;
    g_free(mod->record->last_cmd);
    mod->record->last_cmd = g_strdup(cmd);
    mod->record->call_order = ++g_call_counter;

    *exit_code = 0;
    return TRUE;
}

static void
test_intercept_module_iface_init(BaconCommandInterceptorInterface *iface)
{
    iface->intercept_command = test_intercept_module_intercept;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestInterceptModule, test_intercept_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_COMMAND_INTERCEPTOR,
                          test_intercept_module_iface_init))

static void
test_intercept_module_finalize(GObject *object)
{
    TestInterceptModule *self = TEST_INTERCEPT_MODULE(object);

    g_free(self->claim_cmd);
    G_OBJECT_CLASS(test_intercept_module_parent_class)->finalize(object);
}

static void
test_intercept_module_class_init(TestInterceptModuleClass *klass)
{
    BaconModuleClass *mod_class = BACON_MODULE_CLASS(klass);

    G_OBJECT_CLASS(klass)->finalize = test_intercept_module_finalize;
    mod_class->activate = test_intercept_module_activate;
    mod_class->get_name = test_intercept_module_get_name;
}

static void
test_intercept_module_init(TestInterceptModule *self)
{
    self->record = NULL;
    self->claim_cmd = NULL;
}

static BaconModule *
test_intercept_module_new(InterceptRecord *record, const gchar *claim_cmd)
{
    TestInterceptModule *self;

    self = g_object_new(TEST_TYPE_INTERCEPT_MODULE, NULL);
    self->record = record;
    self->claim_cmd = g_strdup(claim_cmd);
    return BACON_MODULE(self);
}

static BaconShell *
make_shell(void)
{
    return bacon_shell_new(0);
}

static void
activate_module(BaconModuleManager *mm, BaconModule *mod)
{
    g_assert_true(bacon_module_manager_register(mm, mod));
    g_assert_true(bacon_module_activate(mod));
}

/* ---- Tests ---- */

static void
test_error_handler_fires(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    ErrorRecord rec = { FALSE, 0, NULL, TRUE, 0 };
    g_autoptr(TestErrorModule) mod = test_error_module_new(&rec);

    activate_module(mm, BACON_MODULE(mod));

    /* Trigger command-not-found through the real execution path. */
    bacon_shell_execute_line(shell, "__bacon_definitely_no_such_cmd__");

    g_assert_true(rec.called);
    g_assert_cmpint(rec.last_exit_code, ==, 127);
    g_assert_nonnull(rec.last_message);
    g_assert(g_strstr_len(rec.last_message, -1, "command not found") != NULL);

    g_free(rec.last_message);
}

static void
test_error_handler_first_claim(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    ErrorRecord rec_a = { FALSE, 0, NULL, TRUE, 0 };   /* claims */
    ErrorRecord rec_b = { FALSE, 0, NULL, TRUE, 0 };   /* should not run */
    g_autoptr(TestErrorModule) mod_a = test_error_module_new_full(&rec_a,
                                                                  "err-a");
    g_autoptr(TestErrorModule) mod_b = test_error_module_new_full(&rec_b,
                                                                  "err-b");

    /* Give A a lower priority so it sorts first. */
    bacon_module_set_priority(BACON_MODULE(mod_a), -100);
    bacon_module_set_priority(BACON_MODULE(mod_b), 100);
    activate_module(mm, BACON_MODULE(mod_a));
    activate_module(mm, BACON_MODULE(mod_b));

    reset_counter();
    bacon_shell_execute_line(shell, "__bacon_no_such_cmd_a__");

    g_assert_true(rec_a.called);
    g_assert_cmpint(rec_a.call_order, ==, 1);
    g_assert_false(rec_b.called);

    g_free(rec_a.last_message);
    g_free(rec_b.last_message);
}

static void
test_error_handler_inactive_skipped(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    ErrorRecord rec = { FALSE, 0, NULL, TRUE, 0 };
    g_autoptr(TestErrorModule) mod = test_error_module_new(&rec);

    g_assert_true(bacon_module_manager_register(mm, BACON_MODULE(mod)));
    g_assert_true(bacon_module_activate(BACON_MODULE(mod)));
    /* Now deactivate: dispatch must skip it. */
    bacon_module_deactivate(BACON_MODULE(mod));

    bacon_shell_execute_line(shell, "__bacon_no_such_cmd_inactive__");

    g_assert_false(rec.called);
    g_free(rec.last_message);
}

static void
test_signal_handler_fires(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    SignalRecord rec = { FALSE, 0, TRUE, 0 };
    g_autoptr(TestSignalModule) mod = test_signal_module_new(&rec);

    activate_module(mm, BACON_MODULE(mod));

    /* Dispatch directly (the self-pipe wiring forwards to this). */
    g_assert_true(bacon_module_manager_dispatch_signal(mm, SIGUSR1));

    g_assert_true(rec.called);
    g_assert_cmpint(rec.last_signum, ==, SIGUSR1);
}

static void
test_signal_handler_first_claim(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    SignalRecord rec_a = { FALSE, 0, TRUE, 0 };
    SignalRecord rec_b = { FALSE, 0, TRUE, 0 };
    g_autoptr(TestSignalModule) mod_a = test_signal_module_new_full(&rec_a,
                                                                    "sig-a");
    g_autoptr(TestSignalModule) mod_b = test_signal_module_new_full(&rec_b,
                                                                    "sig-b");

    bacon_module_set_priority(BACON_MODULE(mod_a), -100);
    bacon_module_set_priority(BACON_MODULE(mod_b), 100);
    activate_module(mm, BACON_MODULE(mod_a));
    activate_module(mm, BACON_MODULE(mod_b));

    reset_counter();
    g_assert_true(bacon_module_manager_dispatch_signal(mm, SIGUSR2));

    g_assert_true(rec_a.called);
    g_assert_cmpint(rec_a.call_order, ==, 1);
    g_assert_false(rec_b.called);
}

static void
test_input_filter_fires(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    InputRecord rec = { FALSE, NULL };
    g_autoptr(TestInputModule) mod = test_input_module_new(&rec);
    gchar *result;

    activate_module(mm, BACON_MODULE(mod));

    result = bacon_module_manager_dispatch_input_filter(mm, "hello", 5, NULL);
    g_assert_nonnull(result);
    g_assert_cmpstr(result, ==, "hello");
    g_assert_true(rec.called);
    g_assert_cmpstr(rec.last_text, ==, "hello");

    g_free(result);
    g_free(rec.last_text);
}

static void
test_prompt_provider_accumulates(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    PromptRecord rec_a = { FALSE };
    PromptRecord rec_b = { FALSE };
    g_autoptr(TestPromptModule) mod_a = test_prompt_module_new_full(&rec_a,
                                                                    "prmt-a");
    g_autoptr(TestPromptModule) mod_b = test_prompt_module_new_full(&rec_b,
                                                                    "prmt-b");
    GPtrArray *segments;

    activate_module(mm, BACON_MODULE(mod_a));
    activate_module(mm, BACON_MODULE(mod_b));

    segments = bacon_module_manager_dispatch_prompt(mm, shell);
    g_assert_nonnull(segments);
    /* Broadcast: both providers contribute a segment. */
    g_assert_cmpuint(segments->len, ==, 2);
    g_assert_true(rec_a.called);
    g_assert_true(rec_b.called);

    g_ptr_array_unref(segments);
}

static void
test_variable_hook_fires(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    VariableRecord rec = { FALSE, NULL, NULL, NULL };
    g_autoptr(TestVariableModule) mod = test_variable_module_new(&rec);

    activate_module(mm, BACON_MODULE(mod));

    bacon_module_manager_dispatch_variable_changed(mm, "MYVAR", NULL, "42");

    g_assert_true(rec.called);
    g_assert_cmpstr(rec.last_name, ==, "MYVAR");
    g_assert_cmpstr(rec.last_old, ==, "");
    g_assert_cmpstr(rec.last_new, ==, "42");

    g_free(rec.last_name);
    g_free(rec.last_old);
    g_free(rec.last_new);
}

static void
test_priority_order(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    /* Both claim FALSE so the chain is not short-circuited; we observe
     * the full visit order via call_order. */
    ErrorRecord rec_low = { FALSE, 0, NULL, FALSE, 0 };
    ErrorRecord rec_high = { FALSE, 0, NULL, FALSE, 0 };
    g_autoptr(TestErrorModule) mod_low = test_error_module_new_full(&rec_low,
                                                                    "pri-low");
    g_autoptr(TestErrorModule) mod_high = test_error_module_new_full(&rec_high,
                                                                     "pri-high");

    bacon_module_set_priority(BACON_MODULE(mod_low), -100);
    bacon_module_set_priority(BACON_MODULE(mod_high), 100);
    activate_module(mm, BACON_MODULE(mod_low));
    activate_module(mm, BACON_MODULE(mod_high));

    reset_counter();
    bacon_shell_execute_line(shell, "__bacon_no_such_pri__");

    g_assert_true(rec_low.called);
    g_assert_true(rec_high.called);
    g_assert_cmpint(rec_low.call_order, ==, 1);
    g_assert_cmpint(rec_high.call_order, ==, 2);

    g_free(rec_low.last_message);
    g_free(rec_high.last_message);
}

static void
test_no_handlers_no_crash(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    GError *err = g_error_new_literal(BACON_ERROR, BACON_ERROR_EXEC,
                                      "boom");

    /* Empty hook chains: must return FALSE cleanly, no crash. */
    g_assert_false(bacon_module_manager_dispatch_error(mm, NULL, err, 1));
    g_assert_false(bacon_module_manager_dispatch_signal(mm, SIGINT));
    g_assert_null(bacon_module_manager_dispatch_input_filter(mm, "x", 1, NULL));

    g_error_free(err);
}

/* ---- main ---- */


/*
 * A module-provided command is not a builtin and not on $PATH, so it
 * always fails bacon_shell_lookup_command().  The shell used to
 * dispatch the "command not found" error hook right there, and a
 * typo-correction style handler that claimed the error skipped past
 * command-interceptor dispatch entirely -- permanently shadowing any
 * module command whose name resembled an installed binary (dbus, gi,
 * http), while ones with no near match (sandbox, watch) worked.
 *
 * The interceptor must get first refusal on an unknown word.
 */
static void
test_interceptor_beats_claiming_error_handler(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm;
    InterceptRecord irec = { FALSE, NULL, 0 };
    ErrorRecord erec = { FALSE, 0, NULL, TRUE, 0 };
    BaconModule     *interceptor;
    TestErrorModule *greedy;

    mm = bacon_shell_get_module_manager(shell);
    g_assert_nonnull(mm);

    interceptor = test_intercept_module_new(&irec, "zz-not-a-real-command");
    greedy = test_error_module_new(&erec);

    g_assert_true(bacon_module_manager_register(mm, interceptor));
    g_assert_true(bacon_module_manager_register(mm,
                                               BACON_MODULE(greedy)));
    bacon_module_manager_activate_all(mm);

    g_call_counter = 0;
    bacon_shell_execute_line(shell, "zz-not-a-real-command");

    g_assert_true(irec.called);
    g_assert_cmpstr(irec.last_cmd, ==, "zz-not-a-real-command");
    g_assert_false(erec.called);

    g_free(irec.last_cmd);
    g_free(erec.last_message);
    g_object_unref(interceptor);
    g_object_unref(greedy);
}

/* If no interceptor claims the word, the error hook must still fire. */
static void
test_error_handler_still_fires_when_unintercepted(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm;
    InterceptRecord irec = { FALSE, NULL, 0 };
    ErrorRecord erec = { FALSE, 0, NULL, TRUE, 0 };
    BaconModule     *interceptor;
    TestErrorModule *greedy;

    mm = bacon_shell_get_module_manager(shell);
    interceptor = test_intercept_module_new(&irec, "some-other-name");
    greedy = test_error_module_new(&erec);

    g_assert_true(bacon_module_manager_register(mm, interceptor));
    g_assert_true(bacon_module_manager_register(mm,
                                               BACON_MODULE(greedy)));
    bacon_module_manager_activate_all(mm);

    bacon_shell_execute_line(shell, "zz-not-a-real-command");

    g_assert_false(irec.called);
    g_assert_true(erec.called);
    g_assert_cmpint(erec.last_exit_code, ==, 127);

    g_free(irec.last_cmd);
    g_free(erec.last_message);
    g_object_unref(interceptor);
    g_object_unref(greedy);
}

int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    g_test_add_func("/module/dispatch/error-handler-fires",
                    test_error_handler_fires);
    g_test_add_func("/module/dispatch/error-handler-first-claim",
                    test_error_handler_first_claim);
    g_test_add_func("/module/dispatch/error-handler-inactive-skipped",
                    test_error_handler_inactive_skipped);
    g_test_add_func("/module/dispatch/signal-handler-fires",
                    test_signal_handler_fires);
    g_test_add_func("/module/dispatch/signal-handler-first-claim",
                    test_signal_handler_first_claim);
    g_test_add_func("/module/dispatch/input-filter-fires",
                    test_input_filter_fires);
    g_test_add_func("/module/dispatch/prompt-provider-accumulates",
                    test_prompt_provider_accumulates);
    g_test_add_func("/module/dispatch/variable-hook-fires",
                    test_variable_hook_fires);
    g_test_add_func("/module/dispatch/priority-order",
                    test_priority_order);
    g_test_add_func("/module/dispatch/no-handlers-no-crash",
                    test_no_handlers_no_crash);
    g_test_add_func("/module/dispatch/interceptor-beats-claiming-error-handler",
                    test_interceptor_beats_claiming_error_handler);
    g_test_add_func("/module/dispatch/error-handler-fires-when-unintercepted",
                    test_error_handler_still_fires_when_unintercepted);

    return g_test_run();
}
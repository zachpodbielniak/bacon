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
#include "../src/interfaces/bacon-directory-hook.h"
#include "../src/interfaces/bacon-job-hook.h"
#include "../src/interfaces/bacon-pipeline-observer.h"
#include "../src/interfaces/bacon-output-filter.h"
#include "../src/core/bacon-builtins.h"
#include "../src/core/bacon-job-manager.h"
#include "../src/core/bacon-environment.h"
#include "../src/core/bacon-history.h"
#include <glib/gstdio.h>
#include <fcntl.h>
#include <unistd.h>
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


/* ---- Directory-hook test module ---- */

typedef struct {
    gboolean called;
    gchar   *last_new;
} DirRecord;

#define TEST_TYPE_DIR_MODULE (test_dir_module_get_type())
G_DECLARE_FINAL_TYPE(TestDirModule, test_dir_module, TEST, DIR_MODULE,
                     BaconModule)

struct _TestDirModule
{
    BaconModule parent_instance;
    DirRecord  *record;
};

static gboolean
test_dir_module_activate(BaconModule *m) { (void)m; return TRUE; }

static const gchar *
test_dir_module_get_name(BaconModule *m) { (void)m; return "test-dir-module"; }

static void
test_dir_module_on_directory_changed(BaconDirectoryHook *self,
                                     const gchar        *old_path,
                                     const gchar        *new_path)
{
    TestDirModule *mod = TEST_DIR_MODULE(self);

    (void)old_path;
    mod->record->called = TRUE;
    g_free(mod->record->last_new);
    mod->record->last_new = g_strdup(new_path);
}

static void
test_dir_module_iface_init(BaconDirectoryHookInterface *iface)
{
    iface->on_directory_changed = test_dir_module_on_directory_changed;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestDirModule, test_dir_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_DIRECTORY_HOOK,
                          test_dir_module_iface_init))

static void
test_dir_module_class_init(TestDirModuleClass *klass)
{
    BaconModuleClass *mc = BACON_MODULE_CLASS(klass);

    mc->activate = test_dir_module_activate;
    mc->get_name = test_dir_module_get_name;
}

static void
test_dir_module_init(TestDirModule *self) { self->record = NULL; }

static BaconModule *
test_dir_module_new(DirRecord *record)
{
    TestDirModule *self = g_object_new(TEST_TYPE_DIR_MODULE, NULL);

    self->record = record;
    return BACON_MODULE(self);
}

/* ---- Job-hook test module ---- */

typedef struct {
    gboolean started;
    gboolean finished;
    gint     last_exit;
} JobRecord;

#define TEST_TYPE_JOB_MODULE (test_job_module_get_type())
G_DECLARE_FINAL_TYPE(TestJobModule, test_job_module, TEST, JOB_MODULE,
                     BaconModule)

struct _TestJobModule
{
    BaconModule parent_instance;
    JobRecord  *record;
};

static gboolean
test_job_module_activate(BaconModule *m) { (void)m; return TRUE; }

static const gchar *
test_job_module_get_name(BaconModule *m) { (void)m; return "test-job-module"; }

static void
test_job_module_on_job_started(BaconJobHook *self, gpointer job)
{
    (void)job;
    TEST_JOB_MODULE(self)->record->started = TRUE;
}

static void
test_job_module_on_job_finished(BaconJobHook *self, gpointer job,
                                gint exit_code)
{
    TestJobModule *mod = TEST_JOB_MODULE(self);

    (void)job;
    mod->record->finished = TRUE;
    mod->record->last_exit = exit_code;
}

static void
test_job_module_iface_init(BaconJobHookInterface *iface)
{
    iface->on_job_started  = test_job_module_on_job_started;
    iface->on_job_finished = test_job_module_on_job_finished;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestJobModule, test_job_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_JOB_HOOK, test_job_module_iface_init))

static void
test_job_module_class_init(TestJobModuleClass *klass)
{
    BaconModuleClass *mc = BACON_MODULE_CLASS(klass);

    mc->activate = test_job_module_activate;
    mc->get_name = test_job_module_get_name;
}

static void
test_job_module_init(TestJobModule *self) { self->record = NULL; }

static BaconModule *
test_job_module_new(JobRecord *record)
{
    TestJobModule *self = g_object_new(TEST_TYPE_JOB_MODULE, NULL);

    self->record = record;
    return BACON_MODULE(self);
}

/* ---- Pipeline-observer test module ---- */

typedef struct {
    gboolean started;
    gboolean completed;
} ObsRecord;

#define TEST_TYPE_OBS_MODULE (test_obs_module_get_type())
G_DECLARE_FINAL_TYPE(TestObsModule, test_obs_module, TEST, OBS_MODULE,
                     BaconModule)

struct _TestObsModule
{
    BaconModule parent_instance;
    ObsRecord  *record;
};

static gboolean
test_obs_module_activate(BaconModule *m) { (void)m; return TRUE; }

static const gchar *
test_obs_module_get_name(BaconModule *m) { (void)m; return "test-obs-module"; }

static void
test_obs_module_on_stage_started(BaconPipelineObserver *self,
                                 gpointer pipeline, guint stage_index)
{
    (void)pipeline; (void)stage_index;
    TEST_OBS_MODULE(self)->record->started = TRUE;
}

static void
test_obs_module_on_stage_completed(BaconPipelineObserver *self,
                                   gpointer pipeline, guint stage_index,
                                   gint exit_code)
{
    (void)pipeline; (void)stage_index; (void)exit_code;
    TEST_OBS_MODULE(self)->record->completed = TRUE;
}

static void
test_obs_module_iface_init(BaconPipelineObserverInterface *iface)
{
    iface->on_stage_started   = test_obs_module_on_stage_started;
    iface->on_stage_completed = test_obs_module_on_stage_completed;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestObsModule, test_obs_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_PIPELINE_OBSERVER,
                          test_obs_module_iface_init))

static void
test_obs_module_class_init(TestObsModuleClass *klass)
{
    BaconModuleClass *mc = BACON_MODULE_CLASS(klass);

    mc->activate = test_obs_module_activate;
    mc->get_name = test_obs_module_get_name;
}

static void
test_obs_module_init(TestObsModule *self) { self->record = NULL; }

static BaconModule *
test_obs_module_new(ObsRecord *record)
{
    TestObsModule *self = g_object_new(TEST_TYPE_OBS_MODULE, NULL);

    self->record = record;
    return BACON_MODULE(self);
}


/* ---- Output-filter test module ---- */

typedef struct {
    gboolean called;
    gchar   *last_text;
} OutRecord;

#define TEST_TYPE_OUT_MODULE (test_out_module_get_type())
G_DECLARE_FINAL_TYPE(TestOutModule, test_out_module, TEST, OUT_MODULE,
                     BaconModule)

struct _TestOutModule
{
    BaconModule parent_instance;
    OutRecord  *record;
};

static gboolean
test_out_module_activate(BaconModule *m) { (void)m; return TRUE; }

static const gchar *
test_out_module_get_name(BaconModule *m) { (void)m; return "test-out-module"; }

static gchar *
test_out_module_filter_output(BaconOutputFilter *self, const gchar *text,
                              gsize len, gsize *out_len)
{
    TestOutModule *mod = TEST_OUT_MODULE(self);
    gchar *up;

    mod->record->called = TRUE;
    g_free(mod->record->last_text);
    mod->record->last_text = g_strndup(text, len);

    up = g_ascii_strup(text, (gssize)len);
    *out_len = strlen(up);
    return up;
}

static void
test_out_module_iface_init(BaconOutputFilterInterface *iface)
{
    iface->filter_output = test_out_module_filter_output;
}

G_DEFINE_FINAL_TYPE_WITH_CODE(TestOutModule, test_out_module,
    BACON_TYPE_MODULE,
    G_IMPLEMENT_INTERFACE(BACON_TYPE_OUTPUT_FILTER,
                          test_out_module_iface_init))

static void
test_out_module_class_init(TestOutModuleClass *klass)
{
    BaconModuleClass *mc = BACON_MODULE_CLASS(klass);

    mc->activate = test_out_module_activate;
    mc->get_name = test_out_module_get_name;
}

static void
test_out_module_init(TestOutModule *self) { self->record = NULL; }

static BaconModule *
test_out_module_new(OutRecord *record)
{
    TestOutModule *self = g_object_new(TEST_TYPE_OUT_MODULE, NULL);

    self->record = record;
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


/* ==== Hooks must fire from the CORE, not just from direct dispatch ====
 *
 * Every other test in this file calls bacon_module_manager_dispatch_*()
 * itself, which proves the manager forwards to a module but says
 * nothing about whether the shell ever calls it.  Six interfaces were
 * fully implemented and documented while having zero call sites in
 * src/, and these tests are what that gap would have caught.
 */

static void
test_core_fires_variable_hook(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    BaconEnvironment *env = bacon_shell_get_environment(shell);
    VariableRecord rec = { FALSE, NULL, NULL, NULL };
    g_autoptr(TestVariableModule) mod = test_variable_module_new(&rec);

    activate_module(mm, BACON_MODULE(mod));

    /* Setting a variable through the environment, not by dispatching. */
    bacon_environment_set(env, "BACON_CORE_HOOK_VAR", "42");

    g_assert_true(rec.called);
    g_assert_cmpstr(rec.last_name, ==, "BACON_CORE_HOOK_VAR");
    g_assert_cmpstr(rec.last_new, ==, "42");

    g_free(rec.last_name);
    g_free(rec.last_old);
    g_free(rec.last_new);
}

static void
test_core_fires_directory_hook(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    DirRecord rec = { FALSE, NULL };
    BaconModule *mod = test_dir_module_new(&rec);
    gchar *cwd_before;

    bacon_shell_register_default_builtins(shell);
    activate_module(mm, mod);

    cwd_before = g_get_current_dir();

    /* A real cd through the builtin. */
    bacon_shell_execute_line(shell, "cd /tmp");

    g_assert_true(rec.called);
    g_assert_nonnull(rec.last_new);

    /* Put the process back where it started. */
    g_assert_cmpint(g_chdir(cwd_before), ==, 0);
    g_free(cwd_before);

    g_free(rec.last_new);
    g_object_unref(mod);
}

static void
test_core_fires_job_hook(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    BaconJobManager *jm = bacon_shell_get_job_manager(shell);
    JobRecord rec = { FALSE, FALSE, 0 };
    BaconModule *mod = test_job_module_new(&rec);

    activate_module(mm, mod);

    /* Registering a job emits job-started, which the shell bridges. */
    bacon_job_manager_add_job(jm, (GPid)424242, "sleep 1");

    g_assert_true(rec.started);

    g_object_unref(mod);
}

static void
test_core_fires_pipeline_observer(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    ObsRecord rec = { FALSE, FALSE };
    BaconModule *mod = test_obs_module_new(&rec);

    bacon_shell_register_default_builtins(shell);
    activate_module(mm, mod);

    bacon_shell_execute_line(shell, "true");

    g_assert_true(rec.started);
    g_assert_true(rec.completed);

    g_object_unref(mod);
}

static void
test_core_fires_input_filter(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    InputRecord rec = { FALSE, NULL };
    g_autoptr(TestInputModule) mod = test_input_module_new(&rec);

    bacon_shell_register_default_builtins(shell);
    activate_module(mm, BACON_MODULE(mod));

    bacon_shell_execute_line(shell, "true");

    g_assert_true(rec.called);

    g_free(rec.last_text);
}

/* A BaconPipelineObserver implementation must actually be registered
 * into a hook chain.  bacon_pipeline_observer_get_type was missing from
 * interface_hook_map[], so these modules were never even enrolled. */
static void
test_pipeline_observer_is_registered(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    ObsRecord rec = { FALSE, FALSE };
    BaconModule *mod = test_obs_module_new(&rec);

    activate_module(mm, mod);

    /* The observer interface asserts a non-NULL pipeline; this test only
     * cares that the module is enrolled in the hook chain, and the test
     * module ignores the pointer, so any non-NULL value will do. */
    bacon_module_manager_dispatch_pipeline_stage_started(mm, shell, 0);
    g_assert_true(rec.started);

    bacon_module_manager_dispatch_pipeline_stage_completed(mm, shell, 0, 0);
    g_assert_true(rec.completed);

    g_object_unref(mod);
}


/*
 * Output filtering needs the shell to route command output through a
 * pipe; with no filter module loaded it must leave stdout alone, so the
 * capture is gated on an active BaconOutputFilter existing at all.
 */
static void
test_core_fires_output_filter(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    OutRecord rec = { FALSE, NULL };
    BaconModule *mod = test_out_module_new(&rec);
    int devnull;
    int saved_stdout;

    bacon_shell_register_default_builtins(shell);

    /* Before any filter is registered the manager reports none. */
    g_assert_false(bacon_module_manager_has_output_filter(mm));

    activate_module(mm, mod);
    g_assert_true(bacon_module_manager_has_output_filter(mm));

    /* Keep the transformed output out of the TAP stream. */
    saved_stdout = dup(STDOUT_FILENO);
    devnull = open("/dev/null", O_WRONLY);
    g_assert_cmpint(devnull, >=, 0);
    dup2(devnull, STDOUT_FILENO);

    bacon_shell_execute_line(shell, "echo filtered-me");

    dup2(saved_stdout, STDOUT_FILENO);
    close(saved_stdout);
    close(devnull);

    g_assert_true(rec.called);
    g_assert_nonnull(rec.last_text);
    g_assert_nonnull(strstr(rec.last_text, "filtered-me"));

    g_free(rec.last_text);
    g_object_unref(mod);
}


/*
 * Smoke test against the *real* shipped modules.
 *
 * Wiring the hook interfaces turned a dormant bug in syntax_highlight
 * into a live one: as an input filter it returned the command name
 * wrapped in ANSI escapes, and an input filter's return value replaces
 * the line the shell executes, so every command became
 * "command not found". Nothing caught it, because no test had ever
 * executed a command with the shipped module set loaded -- they all
 * register purpose-built test modules instead.
 *
 * This runs a builtin with whatever is in the build tree's module
 * directory and asserts it still works.
 */
static void
test_shipped_modules_do_not_break_commands(void)
{
    g_autoptr(BaconShell) shell = make_shell();
    BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
    BaconEnvironment *env = bacon_shell_get_environment(shell);
    gint ret;

    if (!g_file_test(BACON_DEV_MODULE_DIR, G_FILE_TEST_IS_DIR)) {
        g_test_skip("module build directory not present");
        return;
    }

    bacon_shell_register_default_builtins(shell);
    bacon_module_manager_load_from_directory(mm, BACON_DEV_MODULE_DIR);
    bacon_module_manager_activate_all(mm);
    bacon_module_manager_dispatch_startup(mm, shell);

    /* A builtin must still resolve and run with every module loaded. */
    ret = bacon_shell_execute_line(shell, "true");
    g_assert_cmpint(ret, ==, 0);

    /* And it must still be able to affect shell state. */
    bacon_shell_execute_line(shell, "export BACON_MODSMOKE=ok");
    g_assert_cmpstr(bacon_environment_get(env, "BACON_MODSMOKE"), ==, "ok");

    /* An unknown command must report 127, not be silently swallowed or
     * hang on a module's prompt. */
    ret = bacon_shell_execute_line(shell, "zz-no-such-command-anywhere");
    g_assert_cmpint(ret, ==, 127);
}

/* History suggestions must never become executable input, even when
 * completion has left a trailing space on the submitted command. */
static void
test_autosuggestions_preserves_input(void)
{
	g_autoptr(BaconShell) shell = make_shell();
	BaconModuleManager *mm = bacon_shell_get_module_manager(shell);
	BaconHistory *history = bacon_shell_get_history(shell);
	BaconEnvironment *env = bacon_shell_get_environment(shell);
	g_autoptr(GError) error = NULL;
	g_autofree gchar *filtered = NULL;
	const gchar *command = "git submodule update --init --recursive";
	const gchar *path = BACON_DEV_MODULE_DIR "/autosuggestions.so";
	gsize out_len = 0;
	gint ret;

	if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
		g_test_skip("autosuggestions module not built; run make modules");
		return;
	}

	g_assert_nonnull(bacon_module_manager_load_module(mm, path, &error));
	g_assert_no_error(error);
	bacon_module_manager_activate_all(mm);
	bacon_module_manager_dispatch_startup(mm, shell);
	bacon_shell_register_default_builtins(shell);

	/* Check exact argv text without performing a real submodule update. */
	bacon_history_add(history, "git submodule update --init --recursive ");
	filtered = bacon_module_manager_dispatch_input_filter(mm, command,
	                                                     strlen(command), &out_len);
	g_assert_cmpstr(filtered, ==, command);
	g_assert_cmpuint(out_len, ==, strlen(command));

	/* A history suffix may contain commands: none may run implicitly. */
	bacon_history_add(history,
	                  "export BACON_SUGGEST=ok; export BACON_UNACCEPTED=yes");
	ret = bacon_shell_execute_line(shell, "export BACON_SUGGEST=ok ");
	g_assert_cmpint(ret, ==, 0);
	g_assert_cmpstr(bacon_environment_get(env, "BACON_SUGGEST"), ==, "ok");
	g_assert_null(bacon_environment_get(env, "BACON_UNACCEPTED"));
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

    /* Hooks fired by the core, not by direct dispatch */
    g_test_add_func("/module/core/variable-hook",
                    test_core_fires_variable_hook);
    g_test_add_func("/module/core/directory-hook",
                    test_core_fires_directory_hook);
    g_test_add_func("/module/core/job-hook",
                    test_core_fires_job_hook);
    g_test_add_func("/module/core/pipeline-observer",
                    test_core_fires_pipeline_observer);
    g_test_add_func("/module/core/input-filter",
                    test_core_fires_input_filter);
    g_test_add_func("/module/core/pipeline-observer-registered",
                    test_pipeline_observer_is_registered);
    g_test_add_func("/module/core/output-filter",
                    test_core_fires_output_filter);
    g_test_add_func("/module/core/shipped-modules-smoke",
                    test_shipped_modules_do_not_break_commands);
    g_test_add_func("/module/core/autosuggestions-preserves-input",
                    test_autosuggestions_preserves_input);
    g_test_add_func("/module/dispatch/interceptor-beats-claiming-error-handler",
                    test_interceptor_beats_claiming_error_handler);
    g_test_add_func("/module/dispatch/error-handler-fires-when-unintercepted",
                    test_error_handler_still_fires_when_unintercepted);

    return g_test_run();
}

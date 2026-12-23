#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_replacement_interfaces.h"
#include "./p_test_support.h"

#define P_REPLACEMENT_CHECK(condition)                                                                                                               \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

typedef struct PReplacementHost {
  PPluginLoader *loader;
  PPlugin       *plugin;
  PTestCounter   counter;

  char       journal[256]; /* What the plugin's callbacks reported, in order. */
  uint_large length;
} PReplacementHost;

static uint32 p_replacement_constructed = 0U;

void p_replacement_tests_mark(void) {
  p_replacement_constructed++;
}

static uint32 p_replacement_unmapped = 0U;

void p_replacement_tests_unmapped_mark(void) {
  p_replacement_unmapped++;
}

static void p_replacement_note(void *context, const char *event) {
  PReplacementHost *host = (PReplacementHost *)context;
  uint_large        size = nexus_strings_string_length_get(event);

  P_REPLACEMENT_CHECK(host->length + size < NEXUS_SIZEOF(host->journal));
  nexus_memory_bytes_copy(event, host->journal + host->length, size);
  host->length += size;
}

/*
A host running the fixture, with its counter bound and the journal cleared.
*/
static void p_replacement_host_start_with(ProteusRuntime *runtime, PReplacementHost *host, const char *plugin_path,
                                          PPluginLoaderConfiguration configuration) {
  PTestJournal journal = {NULL, p_replacement_note};
  NexusPath    path    = nexus_filesystem_path_create(plugin_path);

  nexus_memory_object_clear(*host);
  configuration.security_policy.allow_unauthenticated = TRUE;

  journal.context = host;
  host->loader    = proteus_plugin_loader_create(runtime, configuration);
  PROTEUS_PROVIDE(host->loader, PTestJournal, &journal);
  PROTEUS_REQUIRE(host->loader, PTestCounter, NULL, PROTEUS_REQUIRED);

  p_test_error_check(proteus_plugin_loader_plugin_load(host->loader, &path, &host->plugin));
  p_test_error_check(PROTEUS_BIND(host->loader, host->plugin, PTestCounter, &host->counter));

  nexus_memory_bytes_clear(host->journal, NEXUS_SIZEOF(host->journal));
  host->length = 0U;
}

static void p_replacement_host_start(ProteusRuntime *runtime, PReplacementHost *host, const char *plugin_path) {
  PPluginLoaderConfiguration configuration;

  nexus_memory_object_clear(configuration);
  p_replacement_host_start_with(runtime, host, plugin_path, configuration);
}

static void p_replacement_host_stop(PReplacementHost *host) {
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host->loader, host->plugin));
  proteus_plugin_loader_destroy(host->loader);
}

static NexusError *p_replacement_replace(PReplacementHost *host, const char *plugin_path) {
  NexusPath path = nexus_filesystem_path_create(plugin_path);

  return proteus_plugin_loader_plugin_replace(host->loader, host->plugin, &path);
}

/*
The successor was refused with the code, and the old plugin carries on.
*/
static void p_replacement_refusal_check(PReplacementHost *host, const char *plugin_path, NexusErrorCode code, const char *journal) {
  int32       build = host->counter.build(host->counter.context);
  int32       count = host->counter.add(host->counter.context, 0);
  NexusError *error;

  nexus_memory_bytes_clear(host->journal, NEXUS_SIZEOF(host->journal));
  host->length = 0U;
  error        = p_replacement_replace(host, plugin_path);

  P_REPLACEMENT_CHECK(error->code == code);
  P_REPLACEMENT_CHECK(host->counter.build(host->counter.context) == build);
  P_REPLACEMENT_CHECK(host->counter.add(host->counter.context, 0) == count);
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host->journal, journal));
}

static void p_replacement_without_state(ProteusRuntime *runtime) {
  PReplacementHost host;
  PTestExtra       extra;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATELESS_1_PATH);
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 5) == 5);
  PROTEUS_REQUIRE(host.loader, PTestExtra, NULL, PROTEUS_OPTIONAL);
  p_test_error_check(PROTEUS_BIND(host.loader, host.plugin, PTestExtra, &extra));
  P_REPLACEMENT_CHECK(extra.answer(extra.context) == 42);

  /* With nothing to suspend, a successor that cannot start changes nothing. */
  p_replacement_refusal_check(&host, P_REPLACEMENT_FAIL_LOAD_PATH, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "load3 ");
  P_REPLACEMENT_CHECK(extra.answer(extra.context) == 42);
  nexus_memory_bytes_clear(host.journal, NEXUS_SIZEOF(host.journal));
  host.length = 0U;

  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_STATELESS_2_PATH));
  /* The successor lacks the optional interface, so no old pointer is left. */
  P_REPLACEMENT_CHECK(extra.context == NULL && extra.answer == NULL);

  /* The bound table and the handle now answer for the successor. */
  P_REPLACEMENT_CHECK(host.counter.build(host.counter.context) == 2);
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 1) == 1);
  P_REPLACEMENT_CHECK(proteus_plugin_loader_plugin_metadata_get(host.loader, host.plugin).plugin_version == PROTEUS_VERSION(1, 2, 0));
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host.journal, "load2 unload1 "));

  p_replacement_host_stop(&host);
  P_REPLACEMENT_CHECK(host.counter.add == NULL);
}

static void p_replacement_with_state(ProteusRuntime *runtime) {
  PReplacementHost host;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_1_PATH);
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 5) == 5);

  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_STATEFUL_2_PATH));

  P_REPLACEMENT_CHECK(host.counter.build(host.counter.context) == 2);
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 1) == 6);
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host.journal, "suspend1 load2 unload1 "));

  /* The same path again, as after a rebuild in place. */
  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_STATEFUL_2_PATH));
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 1) == 7);

  p_replacement_host_stop(&host);
}

static void p_replacement_rejected_state(ProteusRuntime *runtime) {
  PReplacementHost host;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_1_PATH);
  P_REPLACEMENT_CHECK(host.counter.add(host.counter.context, 5) == 5);

  p_replacement_refusal_check(&host, P_REPLACEMENT_OTHER_STATE_PATH, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "suspend1 load4 resume1 ");

  p_replacement_host_stop(&host);
}

static void p_replacement_failed_resume(ProteusRuntime *runtime) {
  PReplacementHost host;
  NexusError      *error;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_FAIL_RESUME_PATH);
  error = p_replacement_replace(&host, P_REPLACEMENT_OTHER_STATE_PATH);

  P_REPLACEMENT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_PLUGIN_FAILED);
  P_REPLACEMENT_CHECK(host.counter.context == NULL && host.counter.build == NULL && host.counter.add == NULL);

  /* Destroy is all that is left, and it unloads the suspended instance. */
  p_replacement_host_stop(&host);
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host.journal, "suspend3 load4 resume3 unload3 "));
}

static void p_replacement_other_plugin(ProteusRuntime *runtime) {
  PReplacementHost host;
  uint32           constructed;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_1_PATH);
  constructed = p_replacement_constructed;

  p_replacement_refusal_check(&host, P_REPLACEMENT_STRANGER_PATH, GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "");
  P_REPLACEMENT_CHECK(p_replacement_constructed == constructed);

  p_replacement_host_stop(&host);
}

static void p_replacement_downgrade(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PReplacementHost           host;
  uint32                     constructed;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_2_PATH);
  constructed = p_replacement_constructed;
  p_replacement_refusal_check(&host, P_REPLACEMENT_STATEFUL_1_PATH, GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION, "");
  P_REPLACEMENT_CHECK(p_replacement_constructed == constructed);
  p_replacement_host_stop(&host);

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_downgrade = TRUE;
  p_replacement_host_start_with(runtime, &host, P_REPLACEMENT_STATEFUL_2_PATH, configuration);
  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_STATEFUL_1_PATH));
  P_REPLACEMENT_CHECK(host.counter.build(host.counter.context) == 1);
  p_replacement_host_stop(&host);
}

/*
The successor's schemas are compared like a first load's, before the old
plugin is touched.
*/
static void p_replacement_schema_mismatch(ProteusRuntime *runtime) {
  PReplacementHost host;
  uint32           constructed;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_1_PATH);
  constructed = p_replacement_constructed;

  p_replacement_refusal_check(&host, P_REPLACEMENT_OTHER_SCHEMA_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH, "");
  P_REPLACEMENT_CHECK(p_replacement_constructed == constructed);

  p_replacement_host_stop(&host);
}

/*
A table bound with a later minor version holds a successor to that version's
schema, although the host requires only the earlier one.
*/
static void p_replacement_bound_schema_mismatch(ProteusRuntime *runtime) {
  PReplacementHost host;
  PTestCounterWide wide;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_WIDE_1_PATH);
  p_test_error_check(PROTEUS_BIND(host.loader, host.plugin, PTestCounterWide, &wide));
  P_REPLACEMENT_CHECK(wide.add(wide.context, 5) == 5);

  p_replacement_refusal_check(&host, P_REPLACEMENT_WIDE_OTHER_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH, "");
  P_REPLACEMENT_CHECK(wide.scale(wide.context, 2) == 10);

  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_WIDE_2_PATH));
  P_REPLACEMENT_CHECK(wide.build(wide.context) == 2);
  P_REPLACEMENT_CHECK(wide.scale(wide.context, 3) == 15);

  p_replacement_host_stop(&host);
}

/*
A plugin that cannot suspend properly keeps running.
*/
static void p_replacement_failed_suspend(ProteusRuntime *runtime) {
  PReplacementHost host;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_FAIL_SUSPEND_PATH);
  p_replacement_refusal_check(&host, P_REPLACEMENT_STATEFUL_2_PATH, GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "suspend1 ");
  p_replacement_host_stop(&host);

  /* It did suspend, but what it gave cannot be read. */
  p_replacement_host_start(runtime, &host, P_REPLACEMENT_BAD_STATE_PATH);
  p_replacement_refusal_check(&host, P_REPLACEMENT_STATEFUL_2_PATH, GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "suspend1 resume1 ");
  p_replacement_host_stop(&host);
}

/*
The successor is in place by then. The old image stays, because its plugin may
still be using it.
*/
static void p_replacement_failed_unload(ProteusRuntime *runtime) {
  PReplacementHost host;
  uint32           unmapped;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_FAIL_UNLOAD_PATH);
  unmapped = p_replacement_unmapped;

  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_STATELESS_2_PATH));
  P_REPLACEMENT_CHECK(host.counter.build(host.counter.context) == 2);
  P_REPLACEMENT_CHECK(p_replacement_unmapped == unmapped);

  p_replacement_host_stop(&host);
  P_REPLACEMENT_CHECK(p_replacement_unmapped == unmapped + 2U);
}

/*
load and unload may be NULL: there is then nothing to call.
*/
static void p_replacement_without_load_and_unload(ProteusRuntime *runtime) {
  PReplacementHost host;
  uint32           unmapped = p_replacement_unmapped;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_BARE_PATH);
  P_REPLACEMENT_CHECK(PTestCounter_add(&host.counter, 5) == 5);

  p_replacement_host_stop(&host);
  P_REPLACEMENT_CHECK(host.length == 0U);
  P_REPLACEMENT_CHECK(p_replacement_unmapped == unmapped + 1U);
}

/*
A successor without load cannot take state, so none may be dropped silently.
*/
static void p_replacement_successor_without_load(ProteusRuntime *runtime) {
  PReplacementHost host;

  p_replacement_host_start(runtime, &host, P_REPLACEMENT_STATEFUL_1_PATH);
  P_REPLACEMENT_CHECK(PTestCounter_add(&host.counter, 5) == 5);
  p_replacement_refusal_check(&host, P_REPLACEMENT_NO_LOAD_PATH, GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "suspend1 resume1 ");
  p_replacement_host_stop(&host);

  /* Empty state leaves nothing to drop. */
  p_replacement_host_start(runtime, &host, P_REPLACEMENT_EMPTY_STATE_PATH);
  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_NO_LOAD_PATH));
  P_REPLACEMENT_CHECK(PTestCounter_build(&host.counter) == 2);
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host.journal, "suspend1 unload1 "));
  p_replacement_host_stop(&host);
  P_REPLACEMENT_CHECK(nexus_strings_string_equals(host.journal, "suspend1 unload1 unload2 "));

  /* Neither does an old plugin that cannot suspend, here one without unload. */
  p_replacement_host_start(runtime, &host, P_REPLACEMENT_BARE_PATH);
  p_test_error_check(p_replacement_replace(&host, P_REPLACEMENT_NO_LOAD_PATH));
  P_REPLACEMENT_CHECK(host.length == 0U);
  p_replacement_host_stop(&host);
}

int main(void) {
  EchoRuntime    *echo;
  EchoSink       *sink;
  ProteusRuntime *runtime;

  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink));
  p_test_error_check(echo_runtime_sink_register(echo, sink));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_replacement_without_state(runtime);
  p_replacement_with_state(runtime);
  p_replacement_rejected_state(runtime);
  p_replacement_failed_resume(runtime);
  p_replacement_other_plugin(runtime);
  p_replacement_downgrade(runtime);
  p_replacement_schema_mismatch(runtime);
  p_replacement_bound_schema_mismatch(runtime);
  p_replacement_failed_suspend(runtime);
  p_replacement_failed_unload(runtime);
  p_replacement_without_load_and_unload(runtime);
  p_replacement_successor_without_load(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}

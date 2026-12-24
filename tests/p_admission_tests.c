#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_replacement_interfaces.h"
#include "./p_test_support.h"

#define P_ADMISSION_CHECK(condition)                                                                                                                 \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

typedef struct PAdmissionHost {
  PPluginLoader *loader;
  PTestJournal   journal;

  char       written[256]; /* What the plugin's callbacks reported, in order. */
  uint_large length;
} PAdmissionHost;

static uint32 p_admission_constructed = 0U;
static uint32 p_admission_unmapped    = 0U;

void p_replacement_tests_mark(void) {
  p_admission_constructed++;
}

void p_replacement_tests_unmapped_mark(void) {
  p_admission_unmapped++;
}

static void p_admission_note(void *context, const char *event) {
  PAdmissionHost *host = (PAdmissionHost *)context;
  uint_large      size = nexus_strings_string_length_get(event);

  P_ADMISSION_CHECK(host->length + size < NEXUS_SIZEOF(host->written));
  nexus_memory_bytes_copy(event, host->written + host->length, size);
  host->length += size;
}

static void p_admission_host_create(ProteusRuntime *runtime, PAdmissionHost *host) {
  nexus_memory_object_clear(*host);
  host->journal.context = host;
  host->journal.note    = p_admission_note;
  host->loader          = p_test_unauthenticated_loader_create(runtime);
  PROTEUS_PROVIDE(host->loader, PTestJournal, &host->journal);
  PROTEUS_REQUIRE(host->loader, PTestCounter, NULL, PROTEUS_REQUIRED);
}

static PPlugin *p_admission_admit(PAdmissionHost *host, const char *plugin_path) {
  PPlugin  *plugin;
  NexusPath path = nexus_filesystem_path_create(plugin_path);

  p_test_error_check(proteus_plugin_loader_plugin_admit(host->loader, &path, &plugin));

  return plugin;
}

static void p_admission_runs_nothing(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  uint32         constructed = p_admission_constructed;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_PLUGIN_PATH);

  P_ADMISSION_CHECK(proteus_plugin_loader_plugin_metadata_get(host.loader, plugin).plugin_version == PROTEUS_VERSION(1, 1, 0));
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));

  P_ADMISSION_CHECK(p_admission_constructed == constructed);
  P_ADMISSION_CHECK(host.length == 0U);
  proteus_plugin_loader_destroy(host.loader);
}

static void p_admission_start(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  PTestCounter   counter;
  uint32         constructed = p_admission_constructed;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_PLUGIN_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_start(host.loader, plugin));

  P_ADMISSION_CHECK(p_admission_constructed == constructed + 1U);
  P_ADMISSION_CHECK(nexus_strings_string_equals(host.written, "load1 "));
  p_test_error_check(PROTEUS_BIND(host.loader, plugin, PTestCounter, &counter));
  P_ADMISSION_CHECK(counter.build(counter.context) == 1);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  P_ADMISSION_CHECK(nexus_strings_string_equals(host.written, "load1 unload1 "));
  proteus_plugin_loader_destroy(host.loader);
}

/*
The admitted image is what starts, whatever is at the path by then.
*/
static void p_admission_changed_file(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  PTestCounter   counter;
  NexusPath      original = nexus_filesystem_path_create(P_ADMISSION_PLUGIN_PATH);
  NexusPath      other    = nexus_filesystem_path_create(P_ADMISSION_OTHER_PATH);
  NexusPath      copy     = nexus_filesystem_path_create(P_ADMISSION_COPY_PATH);

  p_test_error_check(nexus_filesystem_file_copy(&original, &copy));
  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_COPY_PATH);
  p_test_error_check(nexus_filesystem_file_copy(&other, &copy));

  p_test_error_check(proteus_plugin_loader_plugin_start(host.loader, plugin));
  p_test_error_check(PROTEUS_BIND(host.loader, plugin, PTestCounter, &counter));
  P_ADMISSION_CHECK(counter.build(counter.context) == 1);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  proteus_plugin_loader_destroy(host.loader);
}

/*
Unloading an unstarted plugin gives up its admission and runs nothing.
*/
static void p_admission_unload(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  uint32         constructed = p_admission_constructed;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_PLUGIN_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_unload(host.loader, plugin));
  p_test_error_check(proteus_plugin_loader_plugin_unload(host.loader, plugin));
  P_ADMISSION_CHECK(proteus_plugin_loader_plugin_metadata_get(host.loader, plugin).plugin_version == PROTEUS_VERSION(1, 1, 0));
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));

  P_ADMISSION_CHECK(p_admission_constructed == constructed && host.length == 0U);
  proteus_plugin_loader_destroy(host.loader);
}

/*
A start that fails leaves a handle to destroy, with the image unloaded.
*/
static void p_admission_failed_load(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  NexusError    *error;
  uint32         unmapped = p_admission_unmapped;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_FAIL_LOAD_PATH);
  error  = proteus_plugin_loader_plugin_start(host.loader, plugin);

  P_ADMISSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE);
  P_ADMISSION_CHECK(p_admission_unmapped == unmapped + 1U);
  P_ADMISSION_CHECK(proteus_plugin_loader_plugin_metadata_get(host.loader, plugin).plugin_version == PROTEUS_VERSION(1, 3, 0));
  p_test_error_check(proteus_plugin_loader_plugin_unload(host.loader, plugin));
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  P_ADMISSION_CHECK(nexus_strings_string_equals(host.written, "load3 "));
  proteus_plugin_loader_destroy(host.loader);
}

/*
An image that cannot be unloaded after a failed start stays with the loader, and
neither the handle nor the loader is stuck with it.
*/
static void p_admission_pinned_failed_load(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  NexusError    *error;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_PINNED_PATH);
  error  = proteus_plugin_loader_plugin_start(host.loader, plugin);

  P_ADMISSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  P_ADMISSION_CHECK(nexus_strings_string_equals(host.written, "load3 "));
  proteus_plugin_loader_destroy(host.loader);
}

/*
Start hands out the tables the host offers then, so it checks them again.
*/
static void p_admission_interfaces_changed(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin;
  NexusError    *error;
  uint32         constructed = p_admission_constructed;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_OTHER_PATH);
  PROTEUS_REQUIRE(host.loader, PTestExtra, NULL, PROTEUS_REQUIRED);
  error = proteus_plugin_loader_plugin_start(host.loader, plugin);

  P_ADMISSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  P_ADMISSION_CHECK(p_admission_constructed == constructed && host.length == 0U);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  proteus_plugin_loader_destroy(host.loader);
}

/*
A required interface the host never declared may still be connected, so only
start refuses it. A load has no time to connect, and refuses at once.
*/
static void p_admission_undeclared_interface(ProteusRuntime *runtime) {
  PAdmissionHost host;
  PPlugin       *plugin = NULL;
  NexusPath      path   = nexus_filesystem_path_create(P_ADMISSION_PLUGIN_PATH);
  NexusError    *error;
  uint32         constructed = p_admission_constructed;

  nexus_memory_object_clear(host);
  host.loader = p_test_unauthenticated_loader_create(runtime);

  error = proteus_plugin_loader_plugin_load(host.loader, &path, &plugin);
  P_ADMISSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE && plugin == NULL);

  plugin = p_admission_admit(&host, P_ADMISSION_PLUGIN_PATH);
  error  = proteus_plugin_loader_plugin_start(host.loader, plugin);

  P_ADMISSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  P_ADMISSION_CHECK(p_admission_constructed == constructed);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  proteus_plugin_loader_destroy(host.loader);
}

static void p_admission_declared_interfaces(ProteusRuntime *runtime) {
  PAdmissionHost         host;
  PPlugin               *plugin;
  ProteusPluginInterface use;

  p_admission_host_create(runtime, &host);
  plugin = p_admission_admit(&host, P_ADMISSION_PLUGIN_PATH);

  /* The fixture requires the journal and provides the counter and the extra. */
  P_ADMISSION_CHECK(proteus_plugin_loader_plugin_interface_count_get(host.loader, plugin) == 3U);

  use = proteus_plugin_loader_plugin_interface_get(host.loader, plugin, 0U);
  P_ADMISSION_CHECK(use.direction == PROTEUS_INTERFACE_REQUIRES && use.presence == PROTEUS_REQUIRED);
  P_ADMISSION_CHECK(nexus_strings_string_equals(use.declaration.identifier, "test.journal"));
  P_ADMISSION_CHECK(use.constraint.form == PVF_COMPATIBLE && use.constraint.minimum == PROTEUS_VERSION(1, 0, 0));

  use = proteus_plugin_loader_plugin_interface_get(host.loader, plugin, 1U);
  P_ADMISSION_CHECK(use.direction == PROTEUS_INTERFACE_PROVIDES);
  P_ADMISSION_CHECK(nexus_strings_string_equals(use.declaration.identifier, "test.counter"));
  P_ADMISSION_CHECK(use.declaration.version == PROTEUS_VERSION(1, 0, 0) && use.declaration.function_count == 2U);
  /* The copy is the head of the record alone, without the image's schema. */
  P_ADMISSION_CHECK(use.declaration.record_size == NEXUS_SIZEOF(use.declaration));

  p_test_error_check(proteus_plugin_loader_plugin_destroy(host.loader, plugin));
  proteus_plugin_loader_destroy(host.loader);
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

  p_admission_runs_nothing(runtime);
  p_admission_start(runtime);
  p_admission_changed_file(runtime);
  p_admission_unload(runtime);
  p_admission_failed_load(runtime);
  p_admission_pinned_failed_load(runtime);
  p_admission_interfaces_changed(runtime);
  p_admission_undeclared_interface(runtime);
  p_admission_declared_interfaces(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}

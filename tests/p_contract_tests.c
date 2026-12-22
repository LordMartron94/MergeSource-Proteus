#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_contract_interfaces.h"

#define P_CONTRACT_CHECK(condition)                                                                                                                  \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static uint32 p_contract_constructed = 0U;

typedef struct PContractHost {
  uint32 written;
  char   last[64];
} PContractHost;

void p_contract_tests_mark(void) {
  p_contract_constructed++;
}

static void p_contract_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

static void p_contract_write(void *context, int32 level, const char *text) {
  PContractHost *host = (PContractHost *)context;

  (void)level;
  host->written++;
  nexus_memory_bytes_clear(host->last, NEXUS_SIZEOF(host->last));
  nexus_memory_bytes_copy(text, host->last, nexus_strings_string_length_get(text));
}

static PPluginLoader *p_contract_loader_create(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;

  return proteus_plugin_loader_create(runtime, configuration);
}

static void p_contract_call_each_other(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   greeter;
  PPluginLoader *loader = p_contract_loader_create(runtime);
  PPlugin       *plugin;
  NexusPath      path = nexus_filesystem_path_create(P_CONTRACT_PLUGIN_PATH);

  log.context = &host;
  PROTEUS_PROVIDE(loader, PTestLog, &log);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_REQUIRED);

  /* The plugin was built against this header, 1.1. */
  p_contract_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));

  P_CONTRACT_CHECK(greeter.greet(greeter.context, "world") == 5);
  P_CONTRACT_CHECK(host.written == 1U);
  P_CONTRACT_CHECK(nexus_strings_string_equals(host.last, "world"));

  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  P_CONTRACT_CHECK(greeter.greet == NULL && greeter.imports_get == NULL && greeter.context == NULL);

  proteus_plugin_loader_destroy(loader);
}

/* A host that provides the log and expects the greeter, optionally or not. */
static PPluginLoader *p_contract_host_create(ProteusRuntime *runtime, const PTestLog *log) {
  PPluginLoader *loader = p_contract_loader_create(runtime);

  PROTEUS_PROVIDE(loader, PTestLog, log);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_REQUIRED);

  return loader;
}

/* The load is refused with the code, and no code of the plugin has run. */
static void p_contract_refusal_check(PPluginLoader *loader, const char *plugin_path, NexusErrorCode code) {
  PPlugin    *plugin      = NULL;
  NexusPath   path        = nexus_filesystem_path_create(plugin_path);
  uint32      constructed = p_contract_constructed;
  NexusError *error       = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_CONTRACT_CHECK(error->code == code);
  P_CONTRACT_CHECK(plugin == NULL);
  P_CONTRACT_CHECK(p_contract_constructed == constructed);
}

static PPlugin *p_contract_load(PPluginLoader *loader, const char *plugin_path) {
  PPlugin  *plugin;
  NexusPath path        = nexus_filesystem_path_create(plugin_path);
  uint32    constructed = p_contract_constructed;

  p_contract_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  /* The mark that the refusals rely on does move when the plugin runs. */
  P_CONTRACT_CHECK(p_contract_constructed == constructed + 1U);

  return plugin;
}

static void p_contract_refusals(ProteusRuntime *runtime) {
  PContractHost            host      = {0};
  PTestLog                 log       = {NULL, p_contract_write};
  ProteusVersionConstraint exact_old = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(1, 0, 0));
  PPluginLoader           *loader;

  log.context = &host;

  /* The plugin requires something the host does not offer. */
  loader = p_contract_host_create(runtime, &log);
  p_contract_refusal_check(loader, P_CONTRACT_NEEDS_CLOCK_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_contract_refusal_check(loader, P_CONTRACT_LOG_MAJOR_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  p_contract_refusal_check(loader, P_CONTRACT_BAD_CONSTRAINT_PATH, GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT);
  /* The host requires greeter 1.1; this plugin has 1.0. */
  p_contract_refusal_check(loader, P_CONTRACT_OLDER_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  /* The host's own constraint replaces the default. */
  PROTEUS_REQUIRE(loader, PTestGreeter, &exact_old, PROTEUS_REQUIRED);
  p_contract_refusal_check(loader, P_CONTRACT_PLUGIN_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  proteus_plugin_loader_destroy(loader);

  /* The host requires something the plugin does not provide. */
  loader = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_REQUIRED);
  p_contract_refusal_check(loader, P_CONTRACT_PLUGIN_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  proteus_plugin_loader_destroy(loader);

  /* A host that offers nothing. */
  loader = p_contract_loader_create(runtime);
  p_contract_refusal_check(loader, P_CONTRACT_PLUGIN_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_optional(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   greeter;
  PTestClock     clock;
  PPluginLoader *loader;
  PPlugin       *plugin;

  log.context = &host;
  loader      = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_OPTIONAL);
  plugin = p_contract_load(loader, P_CONTRACT_WANTS_CLOCK_PATH);
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));

  /* The plugin's import of the absent clock is zeroed. */
  P_CONTRACT_CHECK(greeter.imports_get(greeter.context) == P_TEST_LOG_WRITE_PRESENT);

  /* So is the host's table for the clock the plugin does not provide. */
  nexus_memory_bytes_set(&clock, NEXUS_SIZEOF(clock), 0xA5);
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestClock, &clock));
  P_CONTRACT_CHECK(clock.context == NULL && clock.now == NULL);

  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_unknown_functions(ProteusRuntime *runtime) {
  PContractHost            host  = {0};
  PTestLog                 log   = {NULL, p_contract_write};
  ProteusVersionConstraint first = PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0));
  PTestGreeter             greeter;
  PPluginLoader           *loader;
  PPlugin                 *plugin;

  log.context = &host;

  /* A newer plugin: the host has no flush to give and never sees extra. */
  loader = p_contract_host_create(runtime, &log);
  plugin = p_contract_load(loader, P_CONTRACT_NEWER_PATH);
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));
  P_CONTRACT_CHECK(greeter.imports_get(greeter.context) == P_TEST_LOG_WRITE_PRESENT);
  P_CONTRACT_CHECK(greeter.greet(greeter.context, "new") == 3);
  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);

  /* An older plugin: what it lacks is NULL for the host. */
  loader = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestGreeter, &first, PROTEUS_REQUIRED);
  plugin = p_contract_load(loader, P_CONTRACT_OLDER_PATH);
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));
  P_CONTRACT_CHECK(greeter.greet(greeter.context, "old") == 3);
  P_CONTRACT_CHECK(greeter.imports_get == NULL);
  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_bound_tables(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   first;
  PTestGreeter   second;
  PPluginLoader *loader;
  PPlugin       *plugin;
  PPlugin       *other;

  log.context = &host;
  loader      = p_contract_host_create(runtime, &log);
  plugin      = p_contract_load(loader, P_CONTRACT_PLUGIN_PATH);
  other       = p_contract_load(loader, P_CONTRACT_NEWER_PATH);

  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &first));
  p_contract_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &second));
  /* Bound again to another plugin, a table follows that one. */
  p_contract_error_check(PROTEUS_BIND(loader, other, PTestGreeter, &second));

  p_contract_error_check(proteus_plugin_loader_plugin_unload(loader, plugin));
  P_CONTRACT_CHECK(first.greet == NULL && first.imports_get == NULL);
  P_CONTRACT_CHECK(second.greet(second.context, "kept") == 4);

  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, other));
  P_CONTRACT_CHECK(second.greet == NULL);

  p_contract_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

int main(void) {
  EchoRuntime    *echo;
  EchoSink       *sink;
  ProteusRuntime *runtime;

  p_contract_error_check(echo_runtime_create(NULL, &echo));
  p_contract_error_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink));
  p_contract_error_check(echo_runtime_sink_register(echo, sink));
  p_contract_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_contract_call_each_other(runtime);
  p_contract_refusals(runtime);
  p_contract_optional(runtime);
  p_contract_unknown_functions(runtime);
  p_contract_bound_tables(runtime);

  proteus_runtime_destroy(runtime);
  p_contract_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}

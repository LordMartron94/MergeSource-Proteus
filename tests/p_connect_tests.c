#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_connect_interfaces.h"
#include "./p_replacement_interfaces.h"
#include "./p_test_support.h"

#define P_CONNECT_CHECK(condition)                                                                                                                   \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static uint32 p_connect_constructed = 0U;

void p_replacement_tests_mark(void) {
  p_connect_constructed++;
}

void p_replacement_tests_unmapped_mark(void) {
}

static void p_connect_host_create(ProteusRuntime *runtime, PTestHost *host) {
  p_test_host_create(runtime, host);
  PROTEUS_REQUIRE(host->loader, PTestProbe, NULL, PROTEUS_OPTIONAL);
}

static PPlugin *p_connect_load(PTestHost *host, const char *plugin_path) {
  PPlugin  *plugin;
  NexusPath path = nexus_filesystem_path_create(plugin_path);

  p_test_error_check(proteus_plugin_loader_plugin_load(host->loader, &path, &plugin));

  return plugin;
}

static void p_connect_destroy(PTestHost *host, PPlugin *plugin) {
  p_test_error_check(proteus_plugin_loader_plugin_destroy(host->loader, plugin));
}

static void p_connect_calls(ProteusRuntime *runtime) {
  PTestHost  host;
  PPlugin   *provider;
  PPlugin   *consumer;
  PTestProbe probe;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  consumer = p_test_admit(&host, P_CONNECT_CONSUMER_1_PATH);

  p_test_error_check(proteus_plugin_loader_plugin_connect(host.loader, provider, consumer, P_TEST_PEER_IDENTIFIER));
  p_test_error_check(proteus_plugin_loader_plugin_start(host.loader, consumer));
  p_test_error_check(PROTEUS_BIND(host.loader, consumer, PTestProbe, &probe));

  P_CONNECT_CHECK(nexus_strings_string_equals(host.written, "consumer-connected "));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 1);
  P_CONNECT_CHECK(probe.peer_add(probe.context, 5) == 5);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

static NexusError *p_connect_try(PTestHost *host, PPlugin *provider, PPlugin *consumer) {
  return proteus_plugin_loader_plugin_connect(host->loader, provider, consumer, P_TEST_PEER_IDENTIFIER);
}

/*
A connected, started consumer and the host's view of its peer.
*/
static PPlugin *p_connect_start(PTestHost *host, PPlugin *provider, const char *consumer_path, PTestProbe *out_probe) {
  PPlugin *consumer = p_test_admit(host, consumer_path);

  p_test_error_check(p_connect_try(host, provider, consumer));
  p_test_error_check(proteus_plugin_loader_plugin_start(host->loader, consumer));
  p_test_error_check(PROTEUS_BIND(host->loader, consumer, PTestProbe, out_probe));

  return consumer;
}

/*
A connection that is refused runs none of the consumer's code, and leaves a
required interface for start to refuse.
*/
static void p_connect_refusal_check(ProteusRuntime *runtime, const char *provider_path, const char *consumer_path, NexusErrorCode code) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *consumer;
  NexusError *error;
  uint32      constructed;

  p_connect_host_create(runtime, &host);
  provider    = p_connect_load(&host, provider_path);
  constructed = p_connect_constructed;
  consumer    = p_test_admit(&host, consumer_path);
  error       = p_connect_try(&host, provider, consumer);

  P_CONNECT_CHECK(error->code == code);

  error = proteus_plugin_loader_plugin_start(host.loader, consumer);

  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  P_CONNECT_CHECK(p_connect_constructed == constructed && host.length == 0U);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

static void p_connect_refusals(ProteusRuntime *runtime) {
  p_connect_refusal_check(runtime, P_CONNECT_SILENT_PATH, P_CONNECT_CONSUMER_1_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_connect_refusal_check(runtime, P_CONNECT_MAJOR_PATH, P_CONNECT_CONSUMER_1_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  p_connect_refusal_check(runtime, P_CONNECT_PROVIDER_1_PATH, P_CONNECT_CONSUMER_NEWER_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  p_connect_refusal_check(runtime, P_CONNECT_SCHEMA_PATH, P_CONNECT_CONSUMER_1_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_connect_refusal_check(runtime, P_CONNECT_PROVIDER_1_PATH, P_CONNECT_CONSUMER_SCHEMA_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
}

static const PTestPeer p_connect_host_peer = {NULL, NULL, NULL};

/*
An interface the host offers is the host's to serve. One it only requires, an
extension point it calls, another plugin can require and be connected over,
also when the host required it before the consumer was admitted.
*/
static void p_connect_host_offered(ProteusRuntime *runtime) {
  PTestHost  host;
  PPlugin   *provider;
  PPlugin   *consumer;
  PTestProbe probe;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  PROTEUS_REQUIRE(host.loader, PTestPeer, NULL, PROTEUS_OPTIONAL);
  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 1);
  p_connect_destroy(&host, consumer);

  /* Unconnected, it is refused at start and not at admission. */
  consumer = p_test_admit(&host, P_CONNECT_CONSUMER_1_PATH);
  P_CONNECT_CHECK(proteus_plugin_loader_plugin_start(host.loader, consumer)->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_connect_destroy(&host, consumer);

  consumer = p_test_admit(&host, P_CONNECT_CONSUMER_OPTIONAL_PATH);
  PROTEUS_PROVIDE(host.loader, PTestPeer, &p_connect_host_peer);
  P_CONNECT_CHECK(p_connect_try(&host, provider, consumer)->code == GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

/*
An optional interface is absent, not refused, as one the host offers would be. A
replacement of the provider can then supply it.
*/
static void p_connect_optional(ProteusRuntime *runtime) {
  PTestHost  host;
  PPlugin   *provider;
  PPlugin   *consumer;
  PTestProbe probe;
  NexusPath  silent = nexus_filesystem_path_create(P_CONNECT_SILENT_PATH);
  NexusPath  later  = nexus_filesystem_path_create(P_CONNECT_PROVIDER_4_PATH);

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_OPTIONAL_NEWER_PATH, &probe);

  P_CONNECT_CHECK(probe.peer_build(probe.context) == -1);
  p_connect_destroy(&host, consumer);

  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_OPTIONAL_PATH, &probe);
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &silent));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == -1);
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &later));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 4);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

static void p_connect_provider_replaced(ProteusRuntime *runtime, const char *first_path, const char *next_path, int32 carried) {
  PTestHost  host;
  PPlugin   *provider;
  PPlugin   *started;
  PPlugin   *waiting;
  PTestProbe probe;
  PTestProbe later;
  NexusPath  next = nexus_filesystem_path_create(next_path);

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, first_path);
  started  = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  waiting  = p_test_admit(&host, P_CONNECT_CONSUMER_2_PATH);
  p_test_error_check(p_connect_try(&host, provider, waiting));
  P_CONNECT_CHECK(probe.peer_add(probe.context, 5) == 5);

  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &next));

  P_CONNECT_CHECK(probe.peer_build(probe.context) == 2);
  P_CONNECT_CHECK(probe.peer_add(probe.context, 1) == carried + 1);

  p_test_error_check(proteus_plugin_loader_plugin_start(host.loader, waiting));
  p_test_error_check(PROTEUS_BIND(host.loader, waiting, PTestProbe, &later));
  P_CONNECT_CHECK(later.peer_build(later.context) == 2);

  p_connect_destroy(&host, waiting);
  p_connect_destroy(&host, started);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

/*
A successor that fails, or that a connected consumer cannot take, leaves the old
provider in service.
*/
static void p_connect_provider_kept(ProteusRuntime *runtime, const char *next_path, NexusErrorCode code) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *consumer;
  PTestProbe  probe;
  NexusError *error;
  NexusPath   next = nexus_filesystem_path_create(next_path);

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  error    = proteus_plugin_loader_plugin_replace(host.loader, provider, &next);

  P_CONNECT_CHECK(error->code == code);
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 1);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

static void p_connect_provider_gone(ProteusRuntime *runtime) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *started;
  PPlugin    *waiting;
  PTestProbe  probe;
  NexusError *error;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  started  = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  waiting  = p_test_admit(&host, P_CONNECT_CONSUMER_2_PATH);
  p_test_error_check(p_connect_try(&host, provider, waiting));

  p_test_error_check(proteus_plugin_loader_plugin_unload(host.loader, provider));

  P_CONNECT_CHECK(probe.peer_build(probe.context) == -1);
  P_CONNECT_CHECK(probe.peer_add(probe.context, 1) == -1);
  error = proteus_plugin_loader_plugin_start(host.loader, waiting);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);

  /* The provider first, then its consumers. */
  p_connect_destroy(&host, provider);
  p_connect_destroy(&host, started);
  p_connect_destroy(&host, waiting);

  /* Destroying the provider alone zeroes too. */
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  started  = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  p_connect_destroy(&host, provider);
  P_CONNECT_CHECK(probe.peer_build(probe.context) == -1);

  p_connect_destroy(&host, started);
  proteus_plugin_loader_destroy(host.loader);
}

/*
Nothing is left to write into a consumer that went first, however it went.
*/
static void p_connect_consumer_gone(ProteusRuntime *runtime) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *started;
  PPlugin    *waiting;
  PPlugin    *unstartable;
  PTestProbe  probe;
  NexusError *error;
  NexusPath   next = nexus_filesystem_path_create(P_CONNECT_PROVIDER_2_PATH);

  p_connect_host_create(runtime, &host);
  provider    = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  started     = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  waiting     = p_test_admit(&host, P_CONNECT_CONSUMER_2_PATH);
  unstartable = p_test_admit(&host, P_CONNECT_CONSUMER_FAIL_LOAD_PATH);
  p_test_error_check(p_connect_try(&host, provider, waiting));
  p_test_error_check(p_connect_try(&host, provider, unstartable));
  error = proteus_plugin_loader_plugin_start(host.loader, unstartable);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE);
  P_CONNECT_CHECK(nexus_strings_string_contains(error->message, "failed during initialization: cannot start"));

  p_connect_destroy(&host, started);
  p_connect_destroy(&host, waiting);
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &next));
  p_connect_destroy(&host, provider);
  p_connect_destroy(&host, unstartable);
  proteus_plugin_loader_destroy(host.loader);
}

/*
Connecting an import again moves it to the other provider.
*/
static void p_connect_moved(ProteusRuntime *runtime) {
  PTestHost  host;
  PPlugin   *first;
  PPlugin   *second;
  PPlugin   *consumer;
  PTestProbe probe;

  p_connect_host_create(runtime, &host);
  first    = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  second   = p_connect_load(&host, P_CONNECT_SECOND_PATH);
  consumer = p_test_admit(&host, P_CONNECT_CONSUMER_1_PATH);
  p_test_error_check(p_connect_try(&host, first, consumer));
  p_test_error_check(p_connect_try(&host, second, consumer));
  p_test_error_check(proteus_plugin_loader_plugin_start(host.loader, consumer));
  p_test_error_check(PROTEUS_BIND(host.loader, consumer, PTestProbe, &probe));

  p_connect_destroy(&host, first);
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 2);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, second);
  proteus_plugin_loader_destroy(host.loader);
}

static void p_connect_consumer_replaced(ProteusRuntime *runtime) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *consumer;
  PTestProbe  probe;
  NexusError *error;
  NexusPath   second = nexus_filesystem_path_create(P_CONNECT_CONSUMER_2_PATH);
  NexusPath   newer  = nexus_filesystem_path_create(P_CONNECT_CONSUMER_NEWER_PATH);
  NexusPath   failed = nexus_filesystem_path_create(P_CONNECT_CONSUMER_FAIL_LOAD_PATH);
  NexusPath   alone  = nexus_filesystem_path_create(P_CONNECT_CONSUMER_ALONE_PATH);
  NexusPath   next   = nexus_filesystem_path_create(P_CONNECT_PROVIDER_2_PATH);
  uint32      constructed;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);

  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, consumer, &second));
  P_CONNECT_CHECK(nexus_strings_string_equals(host.written, "consumer-connected consumer-connected "));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 1);

  /* The provider does not have what this successor requires: none of it runs. */
  constructed = p_connect_constructed;
  error       = proteus_plugin_loader_plugin_replace(host.loader, consumer, &newer);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  P_CONNECT_CHECK(p_connect_constructed == constructed);

  error = proteus_plugin_loader_plugin_replace(host.loader, consumer, &failed);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE);

  /* The old consumer is still the connected one. */
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &next));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 2);

  /* A successor that requires no peer drops the connection. */
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, consumer, &alone));
  P_CONNECT_CHECK(probe.peer_build(probe.context) == -1);
  error = proteus_plugin_loader_plugin_replace(host.loader, consumer, &failed);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);

  p_connect_destroy(&host, provider);
  p_connect_destroy(&host, consumer);
  proteus_plugin_loader_destroy(host.loader);
}

/*
A withdrawn interface is offered to no later load, start or replacement, and
withdrawing it leaves the other offers. It can then be offered again.
*/
static void p_connect_withdrawn(ProteusRuntime *runtime) {
  PTestHost   host;
  PPlugin    *provider;
  PPlugin    *waiting;
  PPlugin    *refused;
  NexusError *error;
  NexusPath   path = nexus_filesystem_path_create(P_CONNECT_PROVIDER_2_PATH);
  uint32      constructed;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  waiting  = p_test_admit(&host, P_CONNECT_PROVIDER_2_PATH);

  P_CONNECT_CHECK(proteus_plugin_loader_interface_is_offered(host.loader, P_TEST_JOURNAL_IDENTIFIER));
  P_CONNECT_CHECK(proteus_plugin_loader_interface_withdraw(host.loader, P_TEST_JOURNAL_IDENTIFIER));
  P_CONNECT_CHECK(!proteus_plugin_loader_interface_is_offered(host.loader, P_TEST_JOURNAL_IDENTIFIER));
  P_CONNECT_CHECK(!proteus_plugin_loader_interface_withdraw(host.loader, P_TEST_JOURNAL_IDENTIFIER));

  constructed = p_connect_constructed;
  error       = proteus_plugin_loader_plugin_load(host.loader, &path, &refused);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  P_CONNECT_CHECK(p_connect_constructed == constructed);
  error = proteus_plugin_loader_plugin_start(host.loader, waiting);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  error = proteus_plugin_loader_plugin_replace(host.loader, provider, &path);
  P_CONNECT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);

  PROTEUS_PROVIDE(host.loader, PTestJournal, &host.journal);
  p_test_error_check(proteus_plugin_loader_plugin_replace(host.loader, provider, &path));

  p_connect_destroy(&host, waiting);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

/*
Once the host has withdrawn an interface it offered, a plugin can serve it.
*/
static void p_connect_withdrawn_served(ProteusRuntime *runtime) {
  PTestHost  host;
  PPlugin   *provider;
  PPlugin   *consumer;
  PTestProbe probe;

  p_connect_host_create(runtime, &host);
  provider = p_connect_load(&host, P_CONNECT_PROVIDER_1_PATH);
  PROTEUS_PROVIDE(host.loader, PTestPeer, &p_connect_host_peer);
  P_CONNECT_CHECK(proteus_plugin_loader_interface_withdraw(host.loader, P_TEST_PEER_IDENTIFIER));
  consumer = p_connect_start(&host, provider, P_CONNECT_CONSUMER_1_PATH, &probe);
  P_CONNECT_CHECK(probe.peer_build(probe.context) == 1);

  p_connect_destroy(&host, consumer);
  p_connect_destroy(&host, provider);
  proteus_plugin_loader_destroy(host.loader);
}

int main(void) {
  EchoRuntime    *echo;
  ProteusRuntime *runtime;

  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_connect_calls(runtime);
  p_connect_refusals(runtime);
  p_connect_host_offered(runtime);
  p_connect_optional(runtime);
  p_connect_provider_replaced(runtime, P_CONNECT_PROVIDER_1_PATH, P_CONNECT_PROVIDER_2_PATH, 0);
  p_connect_provider_replaced(runtime, P_CONNECT_STATEFUL_1_PATH, P_CONNECT_STATEFUL_2_PATH, 5);
  p_connect_provider_kept(runtime, P_CONNECT_FAIL_LOAD_PATH, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE);
  p_connect_provider_kept(runtime, P_CONNECT_MAJOR_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  p_connect_provider_kept(runtime, P_CONNECT_SCHEMA_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_connect_provider_kept(runtime, P_CONNECT_SILENT_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_connect_provider_gone(runtime);
  p_connect_consumer_gone(runtime);
  p_connect_moved(runtime);
  p_connect_consumer_replaced(runtime);
  p_connect_withdrawn(runtime);
  p_connect_withdrawn_served(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}

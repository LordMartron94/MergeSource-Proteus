/* One build or another needs each of these, and no build needs all. */
#include <nexus.h>   /* IWYU pragma: keep */
#include <proteus.h> /* IWYU pragma: keep */
#include <proteus_plugin_api.h>

#include "../p_connect_interfaces.h" /* IWYU pragma: keep */
#include "../p_replacement_interfaces.h"

/*
One source, many builds: providers of test.peer and, with P_CONNECT_CONSUMER,
plugins that require it. P_CONNECT_BUILD numbers the build and is its minor
version.
*/

__attribute__((constructor)) static void p_connect_construct(void) {
  p_replacement_tests_mark();
}

PROTEUS_IMPORT_DEFINE(PTestJournal);

#define P_CONNECT_NOTE(event) PTestJournal_import.note(PTestJournal_import.context, event)

#ifdef P_CONNECT_CONSUMER

#  ifndef P_CONNECT_ALONE
PROTEUS_IMPORT_DEFINE(PTestPeer);
#  endif

static int32 p_connect_peer_build(void *context) {
  (void)context;

#  ifndef P_CONNECT_ALONE
  if (PTestPeer_import.build != NULL) {
    return PTestPeer_import.build(PTestPeer_import.context);
  }
#  endif

  return -1;
}

static int32 p_connect_peer_add(void *context, int32 amount) {
  (void)context;

#  if !defined(P_CONNECT_ALONE) && !defined(P_CONNECT_OTHER_SCHEMA)
  if (PTestPeer_import.add != NULL) {
    return PTestPeer_import.add(PTestPeer_import.context, amount);
  }
#  endif

  (void)amount;

  return -1;
}

PROTEUS_EXPORT_DEFINE(PTestProbe) = {NULL, p_connect_peer_build, p_connect_peer_add};

static NexusError *p_connect_load(const ProteusState *state, void **out_user_data) {
  (void)state;

  /* The peer is there before the consumer's first call. */
  P_CONNECT_NOTE(p_connect_peer_build(NULL) < 0 ? "consumer-alone " : "consumer-connected ");

#  ifdef P_CONNECT_FAIL_LOAD
  return PROTEUS_PLUGIN_FAILURE("cannot start");
#  endif

  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_connect_lifecycle = {p_connect_load, NULL, NULL, NULL};

#  ifndef P_CONNECT_PRESENCE
#    define P_CONNECT_PRESENCE PROTEUS_REQUIRED
#  endif
#  ifndef P_CONNECT_MINOR_NEEDED
#    define P_CONNECT_MINOR_NEEDED 0
#  endif
#  ifdef P_CONNECT_ALONE
#    define P_CONNECT_REQUIRES_PEER(R)
#  else
#    define P_CONNECT_REQUIRES_PEER(R) R(PTestPeer, P_CONNECT_PRESENCE, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, P_CONNECT_MINOR_NEEDED, 0)))
#  endif
#  define P_CONNECT_REQUIRES(R) R(PTestJournal, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0))) P_CONNECT_REQUIRES_PEER(R)
#  define P_CONNECT_PROVIDES(P) P(PTestProbe)

PROTEUS_PLUGIN_DEFINE("Connect consumer", "proteus.test.consumer", PROTEUS_VERSION(1, P_CONNECT_BUILD, 0), P_CONNECT_REQUIRES, P_CONNECT_PROVIDES,
                      p_connect_lifecycle);

#else

#  if !defined(P_CONNECT_SILENT) && !defined(P_CONNECT_OTHER_SCHEMA)
static int32 p_connect_count = 0;
#  endif

#  ifndef P_CONNECT_SILENT
static int32 p_connect_build(void *context) {
  (void)context;

  return P_CONNECT_BUILD;
}

#    ifdef P_CONNECT_OTHER_SCHEMA
/*
Never called: no consumer of another schema connects.
*/
static int32 p_connect_add(void *context, uint32 amount) {
  (void)context;
  (void)amount;

  return 0;
}
#    else
static int32 p_connect_add(void *context, int32 amount) {
  (void)context;
  p_connect_count += amount;

  return p_connect_count;
}
#    endif

PROTEUS_EXPORT_DEFINE(PTestPeer) = {NULL, p_connect_build, p_connect_add};
#  endif

#  ifdef P_CONNECT_FAIL_LOAD
static NexusError *p_connect_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  (void)out_user_data;

  return PROTEUS_PLUGIN_FAILURE("cannot start");
}

static const ProteusPluginLifecycle p_connect_lifecycle = {p_connect_load, NULL, NULL, NULL};
#  elif defined(P_CONNECT_STATEFUL)
static NexusError *p_connect_load(const ProteusState *state, void **out_user_data) {
  if (state != NULL) {
    nexus_memory_bytes_copy(state->data, &p_connect_count, NEXUS_SIZEOF(p_connect_count));
  }

  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_connect_suspend(void *user_data, ProteusState *out_state) {
  (void)user_data;

  out_state->data    = (const byte *)&p_connect_count;
  out_state->size    = NEXUS_SIZEOF(p_connect_count);
  out_state->version = 1U;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_connect_resume(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_connect_lifecycle = {p_connect_load, NULL, p_connect_suspend, p_connect_resume};
#  else
static const ProteusPluginLifecycle p_connect_lifecycle = {NULL, NULL, NULL, NULL};
#  endif

#  ifndef P_CONNECT_IDENTIFIER
#    define P_CONNECT_IDENTIFIER "proteus.test.provider"
#  endif
#  define P_CONNECT_REQUIRES(R) R(PTestJournal, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#  ifdef P_CONNECT_SILENT
#    define P_CONNECT_PROVIDES(P)
#  else
#    define P_CONNECT_PROVIDES(P) P(PTestPeer)
#  endif

PROTEUS_PLUGIN_DEFINE("Connect provider", P_CONNECT_IDENTIFIER, PROTEUS_VERSION(1, P_CONNECT_BUILD, 0), P_CONNECT_REQUIRES, P_CONNECT_PROVIDES,
                      p_connect_lifecycle);

#endif

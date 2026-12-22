/*
Built twice, as version 1.1.0 and 1.2.0 of one plugin. The total survives a
replacement because suspend hands it over and load takes it.
*/
#include <nexus.h>
#include <proteus_plugin_api.h>

#include "counter_api.h"

/* Set by the build: the plugin's minor version. */
#ifndef COUNTER_BUILD
#  define COUNTER_BUILD 1
#endif

/* The plugin's own error codes, under identifiers of its own. */
#define COUNTER_ERROR_LIST(X, library, facility) X(COUNTER_UNKNOWN_STATE, 0U, 1U, library, facility)

NEXUS_ERROR_FACILITY_DEFINE(CounterError, NEXUS_PROGRAM_ERROR_LIBRARY_IDENTIFIER_CREATE('E', 'X', 'M', 'P'),
                            NEXUS_PROGRAM_ERROR_FACILITY_IDENTIFIER_CREATE('C', 'N', 'T', 'R'), COUNTER_ERROR_LIST)

/* The layout of the bytes suspend hands over. Change it with the layout. */
#define COUNTER_STATE_VERSION 1U

static int32 counter_total = 0;

static int32 counter_add(void *context, int32 amount) {
  (void)context;

  counter_total += amount;

  return counter_total;
}

static int32 counter_build(void *context) {
  (void)context;

  return COUNTER_BUILD;
}

PROTEUS_EXPORT_DEFINE(ExampleCounter) = {NULL, counter_add, counter_build};

static NexusError *counter_load(const ProteusState *state, void **out_user_data) {
  *out_user_data = NULL;

  /* NULL on a first load. */
  if (state == NULL) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  /* The bytes come from another build: check them before reading. An error
     here leaves the old plugin in service. */
  if (state->version != COUNTER_STATE_VERSION || state->size != NEXUS_SIZEOF(counter_total)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_COUNTER_UNKNOWN_STATE, "unknown counter state");
  }

  nexus_memory_bytes_copy(state->data, &counter_total, NEXUS_SIZEOF(counter_total));

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *counter_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *counter_suspend(void *user_data, ProteusState *out_state) {
  (void)user_data;

  /* A plugin that holds a port, file or thread releases it here. */
  out_state->data    = (const byte *)&counter_total;
  out_state->size    = NEXUS_SIZEOF(counter_total);
  out_state->version = COUNTER_STATE_VERSION;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *counter_resume(void *user_data) {
  (void)user_data;

  /* The successor failed to load: take back what suspend released. */
  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle counter_lifecycle = {counter_load, counter_unload, counter_suspend, counter_resume};

#define COUNTER_PROVIDES(P) P(ExampleCounter)

PROTEUS_PLUGIN_DEFINE("Counter", "com.example.counter", PROTEUS_VERSION(1, COUNTER_BUILD, 0), PROTEUS_NO_INTERFACES, COUNTER_PROVIDES,
                      counter_lifecycle);

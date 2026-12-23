#include <nexus.h>
#include <proteus.h> /* For an error code to fail with. */
#include <proteus_plugin_api.h>

#include "../p_replacement_interfaces.h"

/*
One source, many builds. P_REPLACEMENT_BUILD numbers the build: it is the
plugin's minor version and ends each journal entry.
*/

#ifndef P_REPLACEMENT_STATE_VERSION
#  define P_REPLACEMENT_STATE_VERSION 1U
#endif

#ifndef P_REPLACEMENT_IDENTIFIER
#  define P_REPLACEMENT_IDENTIFIER "proteus.test.replacement"
#endif

#define P_REPLACEMENT_TEXT_(value) #value
#define P_REPLACEMENT_TEXT(value)  P_REPLACEMENT_TEXT_(value)
#define P_REPLACEMENT_NOTE(event)  PTestJournal_import.note(PTestJournal_import.context, event P_REPLACEMENT_TEXT(P_REPLACEMENT_BUILD) " ")

__attribute__((constructor)) static void p_replacement_construct(void) {
  p_replacement_tests_mark();
}

__attribute__((destructor)) static void p_replacement_destruct(void) {
  p_replacement_tests_unmapped_mark();
}

PROTEUS_IMPORT_DEFINE(PTestJournal);

static int32 p_replacement_count = 0;

static int32 p_replacement_build(void *context) {
  (void)context;

  return P_REPLACEMENT_BUILD;
}

#ifdef P_REPLACEMENT_OTHER_SCHEMA
/*
Never called: the host refuses the build.
*/
static int32 p_replacement_add(void *context, uint32 amount) {
  (void)context;
  (void)amount;

  return 0;
}
#else
static int32 p_replacement_add(void *context, int32 amount) {
  (void)context;
  p_replacement_count += amount;

  return p_replacement_count;
}
#endif

#ifdef P_REPLACEMENT_WIDE
#  ifdef P_REPLACEMENT_OTHER_EXTRA
/*
Never called: the host refuses the build.
*/
static int32 p_replacement_scale(void *context, uint32 factor) {
  (void)context;
  (void)factor;

  return 0;
}
#  else
static int32 p_replacement_scale(void *context, int32 factor) {
  (void)context;

  return p_replacement_count * factor;
}
#  endif

PROTEUS_EXPORT_DEFINE(PTestCounterWide) = {NULL, p_replacement_build, p_replacement_add, p_replacement_scale};
#  define P_REPLACEMENT_COUNTER PTestCounterWide
#else
PROTEUS_EXPORT_DEFINE(PTestCounter) = {NULL, p_replacement_build, p_replacement_add};
#  define P_REPLACEMENT_COUNTER PTestCounter
#endif

#ifdef P_REPLACEMENT_EXTRA
static int32 p_replacement_answer(void *context) {
  (void)context;

  return 42;
}

PROTEUS_EXPORT_DEFINE(PTestExtra) = {NULL, p_replacement_answer};
#  define P_REPLACEMENT_EXTRA_PROVIDES(P) P(PTestExtra)
#else
#  define P_REPLACEMENT_EXTRA_PROVIDES(P)
#endif

#ifndef P_REPLACEMENT_NO_LOAD
static NexusError *p_replacement_load(const ProteusState *state, void **out_user_data) {
  P_REPLACEMENT_NOTE("load");

#  ifdef P_REPLACEMENT_FAIL_LOAD
  return PROTEUS_PLUGIN_FAILURE("cannot start");
#  endif

#  ifdef P_REPLACEMENT_STATELESS
  NEXUS_PROGRAM_ASSERT(state == NULL, "a plugin that cannot suspend has no state to pass on");
#  endif

  if (state != NULL) {
    if (state->version != P_REPLACEMENT_STATE_VERSION) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "unknown state version");
    }

    NEXUS_PROGRAM_ASSERT(state->size == NEXUS_SIZEOF(p_replacement_count), "the whole state arrives");
    nexus_memory_bytes_copy(state->data, &p_replacement_count, NEXUS_SIZEOF(p_replacement_count));
  }

  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

#  define P_REPLACEMENT_LOAD p_replacement_load
#else
#  define P_REPLACEMENT_LOAD NULL
#endif

#ifndef P_REPLACEMENT_NO_UNLOAD
static NexusError *p_replacement_unload(void *user_data) {
  (void)user_data;
  P_REPLACEMENT_NOTE("unload");

#  ifdef P_REPLACEMENT_NO_LOAD
  NEXUS_PROGRAM_ASSERT(user_data == NULL, "without load there is no user_data");
#  endif

#  ifdef P_REPLACEMENT_FAIL_UNLOAD
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "still busy");
#  else
  return NEXUS_PROGRAM_ERROR_SUCCESS();
#  endif
}
#  define P_REPLACEMENT_UNLOAD p_replacement_unload
#else
#  define P_REPLACEMENT_UNLOAD NULL
#endif

#ifdef P_REPLACEMENT_STATELESS
static const ProteusPluginLifecycle p_replacement_lifecycle = {P_REPLACEMENT_LOAD, P_REPLACEMENT_UNLOAD, NULL, NULL};
#else
static NexusError *p_replacement_suspend(void *user_data, ProteusState *out_state) {
  (void)user_data;
  P_REPLACEMENT_NOTE("suspend");

  out_state->data    = (const byte *)&p_replacement_count;
  out_state->size    = NEXUS_SIZEOF(p_replacement_count);
  out_state->version = P_REPLACEMENT_STATE_VERSION;

#  ifdef P_REPLACEMENT_EMPTY_STATE
  out_state->size = 0U;
#  endif

#  ifdef P_REPLACEMENT_BAD_STATE
  out_state->data = NULL;
#  endif

#  ifdef P_REPLACEMENT_FAIL_SUSPEND
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "cannot let go");
#  else
  return NEXUS_PROGRAM_ERROR_SUCCESS();
#  endif
}

static NexusError *p_replacement_resume(void *user_data) {
  (void)user_data;
  P_REPLACEMENT_NOTE("resume");

#  ifdef P_REPLACEMENT_FAIL_RESUME
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "cannot take the resources back");
#  else
  return NEXUS_PROGRAM_ERROR_SUCCESS();
#  endif
}

static const ProteusPluginLifecycle p_replacement_lifecycle = {P_REPLACEMENT_LOAD, P_REPLACEMENT_UNLOAD, p_replacement_suspend, p_replacement_resume};
#endif

/*
The list macro names an interface by token, so the chosen name is expanded first.
*/
#define P_REPLACEMENT_PROVIDE_(P, name) P(name)

#define P_REPLACEMENT_REQUIRES(R) R(PTestJournal, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#define P_REPLACEMENT_PROVIDES(P) P_REPLACEMENT_PROVIDE_(P, P_REPLACEMENT_COUNTER) P_REPLACEMENT_EXTRA_PROVIDES(P)

PROTEUS_PLUGIN_DEFINE("Replacement fixture", P_REPLACEMENT_IDENTIFIER, PROTEUS_VERSION(1, P_REPLACEMENT_BUILD, 0), P_REPLACEMENT_REQUIRES,
                      P_REPLACEMENT_PROVIDES, p_replacement_lifecycle);

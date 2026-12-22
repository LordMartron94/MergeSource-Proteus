#include <nexus.h>
#include <proteus_plugin_api.h>

#include "../p_contract_interfaces.h"

__attribute__((constructor)) static void p_contract_construct(void) {
  p_contract_tests_mark();
}

#ifdef P_CONTRACT_OLDER
/*
This one's log import and greeter export are each followed by pointers that are
not NULL, so a copy that ran past either table shows.
*/
static struct {
  PTestLog table;
  void    *after[2];
} p_contract_log_import = {{NULL, NULL}, {&p_contract_log_import, &p_contract_log_import}};
#  define PTestLog_import p_contract_log_import.table
#else
PROTEUS_IMPORT_DEFINE(PTestLog);
#endif
#if defined(P_CONTRACT_NEEDS_CLOCK) || defined(P_CONTRACT_WANTS_CLOCK)
PROTEUS_IMPORT_DEFINE(PTestClock);
#endif

#ifdef P_CONTRACT_SHAPES
PROTEUS_IMPORT_DEFINE(PTestShapes);
#  define P_CONTRACT_SHAPES_USE(R) R(PTestShapes, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#else
#  define P_CONTRACT_SHAPES_USE(R)
#endif

static int32 p_contract_greet(void *context, const char *name) {
  (void)context;

  PTestLog_import.write(PTestLog_import.context, 1, name);

  return (int32)nexus_strings_string_length_get(name);
}

#ifndef P_CONTRACT_OLDER
static int32 p_contract_imports_get(void *context) {
  int32 present = 0;

  (void)context;

  if (PTestLog_import.write != NULL) {
    present |= P_TEST_LOG_WRITE_PRESENT;
  }

#  ifdef P_CONTRACT_NEWER
  if (PTestLog_import.flush != NULL) {
    present |= P_TEST_LOG_FLUSH_PRESENT;
  }
#  endif

#  ifdef P_CONTRACT_WANTS_CLOCK
  if (PTestClock_import.now != NULL || PTestClock_import.context != NULL) {
    present |= P_TEST_CLOCK_PRESENT;
  }
#  endif

  return present;
}
#endif

#ifdef P_CONTRACT_NEWER
static void p_contract_extra(void *context, int32 one, int32 two, int32 three, int32 four, int32 five, int32 six, int32 seven, int32 eight) {
  (void)context;
  (void)one;
  (void)two;
  (void)three;
  (void)four;
  (void)five;
  (void)six;
  (void)seven;
  (void)eight;
}

PROTEUS_EXPORT_DEFINE(PTestGreeter) = {NULL, p_contract_greet, p_contract_imports_get, p_contract_extra};
#elif defined(P_CONTRACT_OLDER)
static struct {
  PTestGreeter table;
  void        *after[2];
} p_contract_greeter_export = {{NULL, p_contract_greet}, {&p_contract_greeter_export, &p_contract_greeter_export}};
#  define PTestGreeter_export p_contract_greeter_export.table
#else
PROTEUS_EXPORT_DEFINE(PTestGreeter) = {NULL, p_contract_greet, p_contract_imports_get};
#endif

static NexusError *p_contract_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  NEXUS_PROGRAM_ASSERT(state == NULL, "a first load carries no state");
  NEXUS_PROGRAM_ASSERT(PTestLog_import.write != NULL, "imports are filled before load");

#ifdef P_CONTRACT_OLDER
  NEXUS_PROGRAM_ASSERT(p_contract_log_import.after[0] == &p_contract_log_import && p_contract_log_import.after[1] == &p_contract_log_import,
                       "filling the imports stays within them");
#endif

  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_contract_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_contract_lifecycle = {p_contract_load, p_contract_unload, NULL, NULL};

#ifdef P_CONTRACT_NEEDS_CLOCK
#  define P_CONTRACT_CLOCK(R) R(PTestClock, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#elif defined(P_CONTRACT_WANTS_CLOCK)
#  define P_CONTRACT_CLOCK(R) R(PTestClock, PROTEUS_OPTIONAL, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#else
#  define P_CONTRACT_CLOCK(R)
#endif

#ifdef P_CONTRACT_LOG_MAJOR
#  define P_CONTRACT_LOG_CONSTRAINT PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(P_CONTRACT_LOG_MAJOR, 0, 0))
#elif defined(P_CONTRACT_BAD_CONSTRAINT)
/* No form at all, as a hostile image could write. */
#  define P_CONTRACT_LOG_CONSTRAINT {0U, 0U, 0U, 0U, {0U}}
#else
#  define P_CONTRACT_LOG_CONSTRAINT PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0))
#endif

#define P_CONTRACT_REQUIRES(R) R(PTestLog, PROTEUS_REQUIRED, P_CONTRACT_LOG_CONSTRAINT) P_CONTRACT_CLOCK(R) P_CONTRACT_SHAPES_USE(R)
#define P_CONTRACT_PROVIDES(P) P(PTestGreeter)

PROTEUS_PLUGIN_DEFINE("Contract fixture", "proteus.test.contract", PROTEUS_VERSION(1, 0, 0), P_CONTRACT_REQUIRES, P_CONTRACT_PROVIDES,
                      p_contract_lifecycle);

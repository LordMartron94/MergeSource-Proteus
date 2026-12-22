#include <nexus.h>
#ifdef P_FIXTURE_FAIL
#  include <proteus.h>
#endif
#include <proteus_plugin_api.h>
#include "../p_toctouc_test_api.h"

#ifdef P_FIXTURE_DEPENDENCY
extern int32 p_dependency_value_get(void);
#endif

#ifdef P_FIXTURE_LARGE
PROTEUS_PLUGIN_EXPORT const byte proteus_toctouc_padding[1024U * 1024U] = {1U};
#endif

__attribute__((constructor)) static void p_fixture_construct(void) {
#ifdef P_FIXTURE_DEPENDENCY
  NEXUS_PROGRAM_ASSERT(p_dependency_value_get() == 73, "dependency must execute");
#endif
  proteus_toctouc_tests_mark(0, P_FIXTURE_ID);
}

static NexusError *p_fixture_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  *out_user_data = NULL;
  proteus_toctouc_tests_mark(1, P_FIXTURE_ID);
#ifdef P_FIXTURE_FAIL
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "test callback failure");
#else
  return NEXUS_PROGRAM_ERROR_SUCCESS();
#endif
}

static NexusError *p_fixture_unload(void *user_data) {
  (void)user_data;
  proteus_toctouc_tests_mark(2, P_FIXTURE_ID);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_fixture_lifecycle = {p_fixture_load, p_fixture_unload, NULL, NULL};

PROTEUS_PLUGIN_DEFINE("TOCTOUC fixture", "proteus.test.toctouc", NEXUS_VERSION_PACK(0, 1, 0, 0), PROTEUS_NO_INTERFACES, PROTEUS_NO_INTERFACES,
                      p_fixture_lifecycle);

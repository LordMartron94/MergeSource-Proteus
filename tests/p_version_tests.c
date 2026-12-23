#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_version_test_api.h"
#include "./p_test_support.h"

#define P_VERSION_CHECK(condition)                                                                                                                   \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static uint32 p_version_constructed = 0U;

void p_version_tests_mark(void) {
  p_version_constructed++;
}

/*
Summary: TRUE when a loader holding the constraint admits the fixture.
Description:
  The fixture's version is 1.4.2. A refusal must be the version's and must run no
  plugin code.
*/
static boolean p_version_load_check(ProteusRuntime *runtime, const char *identifier, ProteusVersionConstraint constraint) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  PPlugin                   *plugin = NULL;
  NexusPath                  path   = nexus_filesystem_path_create(P_VERSION_PLUGIN_PATH);
  NexusError                *error;
  uint32                     constructed = p_version_constructed;
  boolean                    admitted;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;
  loader                                              = proteus_plugin_loader_create(runtime, configuration);
  proteus_plugin_loader_plugin_constraint_set(loader, identifier, &constraint);

  error    = proteus_plugin_loader_plugin_load(loader, &path, &plugin);
  admitted = error->code == GLOBAL_NEXUS_ERROR_SUCCESS;

  if (admitted) {
    P_VERSION_CHECK(p_version_constructed == constructed + 1U);
    p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  } else {
    P_VERSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION);
    P_VERSION_CHECK(plugin == NULL);

    error = proteus_plugin_loader_plugin_admit(loader, &path, &plugin);
    P_VERSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION);
    P_VERSION_CHECK(plugin == NULL);
    P_VERSION_CHECK(p_version_constructed == constructed);
  }

  proteus_plugin_loader_destroy(loader);

  return admitted;
}

static void p_version_exact(ProteusRuntime *runtime) {
  ProteusVersionConstraint same  = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(1, 4, 2));
  ProteusVersionConstraint other = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(1, 4, 1));

  P_VERSION_CHECK(p_version_load_check(runtime, "com.acme.version", same));
  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", other));
}

static boolean p_version_compatible_check(ProteusRuntime *runtime, NexusSemanticVersion version) {
  ProteusVersionConstraint constraint = PROTEUS_VERSION_COMPATIBLE(0U);

  constraint.minimum = version;

  return p_version_load_check(runtime, "com.acme.version", constraint);
}

static boolean p_version_minimum_check(ProteusRuntime *runtime, NexusSemanticVersion version) {
  ProteusVersionConstraint constraint = PROTEUS_VERSION_MINIMUM(0U);

  constraint.minimum = version;

  return p_version_load_check(runtime, "com.acme.version", constraint);
}

static boolean p_version_range_check(ProteusRuntime *runtime, NexusSemanticVersion minimum, NexusSemanticVersion maximum) {
  ProteusVersionConstraint constraint = PROTEUS_VERSION_RANGE(0U, 0U);

  constraint.minimum = minimum;
  constraint.maximum = maximum;

  return p_version_load_check(runtime, "com.acme.version", constraint);
}

static void p_version_compatible(ProteusRuntime *runtime) {
  P_VERSION_CHECK(p_version_compatible_check(runtime, PROTEUS_VERSION(1, 4, 2)));
  P_VERSION_CHECK(p_version_compatible_check(runtime, PROTEUS_VERSION(1, 0, 0)));
  P_VERSION_CHECK(!p_version_compatible_check(runtime, PROTEUS_VERSION(1, 4, 3)));
  P_VERSION_CHECK(!p_version_compatible_check(runtime, PROTEUS_VERSION(2, 0, 0)));
  P_VERSION_CHECK(!p_version_compatible_check(runtime, PROTEUS_VERSION(0, 9, 0)));
}

static void p_version_minimum(ProteusRuntime *runtime) {
  P_VERSION_CHECK(p_version_minimum_check(runtime, PROTEUS_VERSION(1, 4, 2)));
  P_VERSION_CHECK(p_version_minimum_check(runtime, PROTEUS_VERSION(0, 9, 0)));
  P_VERSION_CHECK(!p_version_minimum_check(runtime, PROTEUS_VERSION(1, 4, 3)));
}

static void p_version_range(ProteusRuntime *runtime) {
  P_VERSION_CHECK(p_version_range_check(runtime, PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 4, 2)));
  P_VERSION_CHECK(p_version_range_check(runtime, PROTEUS_VERSION(1, 4, 2), PROTEUS_VERSION(2, 0, 0)));
  P_VERSION_CHECK(!p_version_range_check(runtime, PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 4, 1)));
  P_VERSION_CHECK(!p_version_range_check(runtime, PROTEUS_VERSION(1, 4, 3), PROTEUS_VERSION(2, 0, 0)));
}

static void p_version_exclusions(ProteusRuntime *runtime) {
  ProteusVersionConstraint excluded = {PVF_MINIMUM, 1U, PROTEUS_VERSION(1, 0, 0), 0U, {PROTEUS_VERSION(1, 4, 2)}};
  ProteusVersionConstraint last     = {PVF_COMPATIBLE,
                                       8U,
                                       PROTEUS_VERSION(1, 0, 0),
                                       0U,
                                       {PROTEUS_VERSION(1, 1, 0), PROTEUS_VERSION(1, 1, 1), PROTEUS_VERSION(1, 1, 2), PROTEUS_VERSION(1, 2, 0),
                                        PROTEUS_VERSION(1, 2, 1), PROTEUS_VERSION(1, 3, 0), PROTEUS_VERSION(1, 4, 1), PROTEUS_VERSION(1, 4, 2)}};

  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", excluded));
  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", last));

  /* Only the counted entries exclude. */
  last.excluded_count = 7U;

  P_VERSION_CHECK(p_version_load_check(runtime, "com.acme.version", last));
}

/*
The initialisers count their exclusions themselves.
*/
static void p_version_excluding_initialisers(ProteusRuntime *runtime) {
  ProteusVersionConstraint compatible = PROTEUS_VERSION_COMPATIBLE_EXCLUDING(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 4, 2));
  ProteusVersionConstraint minimum = PROTEUS_VERSION_MINIMUM_EXCLUDING(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 2, 0), PROTEUS_VERSION(1, 4, 2));
  ProteusVersionConstraint range   = PROTEUS_VERSION_RANGE_EXCLUDING(
      PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(2, 0, 0), PROTEUS_VERSION(1, 1, 0), PROTEUS_VERSION(1, 1, 1), PROTEUS_VERSION(1, 1, 2),
      PROTEUS_VERSION(1, 2, 0), PROTEUS_VERSION(1, 2, 1), PROTEUS_VERSION(1, 3, 0), PROTEUS_VERSION(1, 4, 1), PROTEUS_VERSION(1, 4, 2));

  P_VERSION_CHECK(compatible.excluded_count == 1U && minimum.excluded_count == 2U && range.excluded_count == 8U);
  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", compatible));
  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", minimum));
  P_VERSION_CHECK(!p_version_load_check(runtime, "com.acme.version", range));
}

static void p_version_identifier_scope(ProteusRuntime *runtime) {
  ProteusVersionConstraint none = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(9, 0, 0));

  P_VERSION_CHECK(p_version_load_check(runtime, "com.acme.other", none));
  P_VERSION_CHECK(p_version_load_check(runtime, "com.acme.*", none));
}

/*
A later constraint replaces the earlier one and leaves loaded plugins running.
*/
static void p_version_reset(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  PPlugin                   *first      = NULL;
  PPlugin                   *second     = NULL;
  NexusPath                  path       = nexus_filesystem_path_create(P_VERSION_PLUGIN_PATH);
  ProteusVersionConstraint   constraint = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(1, 4, 2));
  NexusError                *error;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;
  loader                                              = proteus_plugin_loader_create(runtime, configuration);
  proteus_plugin_loader_plugin_constraint_set(loader, "com.acme.version", &constraint);
  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &first));

  constraint.minimum = PROTEUS_VERSION(9, 0, 0);
  proteus_plugin_loader_plugin_constraint_set(loader, "com.acme.version", &constraint);
  error = proteus_plugin_loader_plugin_load(loader, &path, &second);

  P_VERSION_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, first));
  proteus_plugin_loader_destroy(loader);
}

int main(void) {
  EchoRuntime    *echo;
  ProteusRuntime *runtime;

  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_version_exact(runtime);
  p_version_compatible(runtime);
  p_version_minimum(runtime);
  p_version_range(runtime);
  p_version_exclusions(runtime);
  p_version_excluding_initialisers(runtime);
  p_version_identifier_scope(runtime);
  p_version_reset(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}

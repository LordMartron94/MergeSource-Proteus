#include <nexus.h>
#include <proteus_plugin_api.h>

static NexusError *hello_world_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  *out_user_data = NULL;

  return nexus_stdio_stdout_write_cstring("Hello, world! Plugin loaded.\n");
}

static NexusError *hello_world_unload(void *user_data) {
  (void)user_data;

  return nexus_stdio_stdout_write_cstring("Goodbye, world! Plugin unloaded.\n");
}

static const ProteusPluginLifecycle hello_world_lifecycle = {hello_world_load, hello_world_unload, NULL, NULL};

PROTEUS_PLUGIN_DEFINE("Hello World", "proteus.test.hello_world", PROTEUS_VERSION(0, 1, 0), PROTEUS_NO_INTERFACES, PROTEUS_NO_INTERFACES,
                      hello_world_lifecycle);

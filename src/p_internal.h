#pragma once

#include <nexus.h>
#include <echo.h>

#include "../proteus.h"

struct ProteusRuntime {
  EchoRuntime *echo;
  EchoSystem  *log_system;
  EchoContext *log_context;
};

struct PLibrary {
  ProteusRuntime *runtime;

  NexusPath plugin_path;

  byte      *mapped_data;
  uint_large mapped_data_size;
};

extern boolean p_path_dynamic_library_is_supported_get(const PLibrary *library);

#pragma once

#include <echo.h>

#include "../proteus.h"

struct ProteusRuntime {
  EchoRuntime *echo;
  EchoSystem  *log_system;
  EchoContext *log_context;
};

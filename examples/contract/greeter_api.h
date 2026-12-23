/*
The header the host publishes. The host and every plugin include it, so both
sides are compiled from one description of the functions.
*/
#pragma once

#include <proteus_plugin_api.h>

/*
What the host offers to plugins.
*/
#define GREETER_LOG_FUNCTIONS(F, I) F(I, void, write, const char *, text)
PROTEUS_INTERFACE_DEFINE(ExampleLog, "example.log", 1, 0, GREETER_LOG_FUNCTIONS, PROTEUS_NO_TYPES)

/*
What the host expects a plugin to provide.
*/
#define GREETER_FUNCTIONS(F, I) F(I, void, greet, const char *, name)
PROTEUS_INTERFACE_DEFINE(ExampleGreeter, "example.greeter", 1, 0, GREETER_FUNCTIONS, PROTEUS_NO_TYPES)

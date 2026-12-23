/*
The header the counter host publishes.
*/
#pragma once

#include <proteus_plugin_api.h>

#define COUNTER_FUNCTIONS(F, I) F(I, int32, add, int32, amount) F(I, int32, build)
PROTEUS_INTERFACE_DEFINE(ExampleCounter, "example.counter", 1, 0, COUNTER_FUNCTIONS, PROTEUS_NO_TYPES)

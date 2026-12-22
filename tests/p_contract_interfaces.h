#pragma once

#include <nexus.h>
#include <proteus_plugin_api.h>

/*
The interfaces the contract host publishes. A fixture built with
P_CONTRACT_NEWER sees one function more in each, as a plugin built against a
later header does; one built with P_CONTRACT_OLDER sees the first only.
*/

#ifdef P_CONTRACT_NEWER
#  define P_TEST_LOG_FUNCTIONS(F) F(void, write, int32, level, const char *, text) F(void, flush)
#  define P_TEST_LOG_MINOR        1
#  define P_TEST_GREETER_FUNCTIONS(F)                                                                                                                \
    F(int32, greet, const char *, name)                                                                                                              \
    F(int32, imports_get) F(void, extra, int32, one, int32, two, int32, three, int32, four, int32, five, int32, six, int32, seven, int32, eight)
#  define P_TEST_GREETER_MINOR 2
#elif defined(P_CONTRACT_OLDER)
#  define P_TEST_LOG_FUNCTIONS(F)     F(void, write, int32, level, const char *, text)
#  define P_TEST_LOG_MINOR            0
#  define P_TEST_GREETER_FUNCTIONS(F) F(int32, greet, const char *, name)
#  define P_TEST_GREETER_MINOR        0
#else
#  define P_TEST_LOG_FUNCTIONS(F)     F(void, write, int32, level, const char *, text)
#  define P_TEST_LOG_MINOR            0
#  define P_TEST_GREETER_FUNCTIONS(F) F(int32, greet, const char *, name) F(int32, imports_get)
#  define P_TEST_GREETER_MINOR        1
#endif

PROTEUS_INTERFACE_DEFINE(PTestLog, "test.log", 1, P_TEST_LOG_MINOR, P_TEST_LOG_FUNCTIONS, PROTEUS_NO_TYPES)

PROTEUS_INTERFACE_DEFINE(PTestGreeter, "test.greeter", 1, P_TEST_GREETER_MINOR, P_TEST_GREETER_FUNCTIONS, PROTEUS_NO_TYPES)

#define P_TEST_CLOCK_FUNCTIONS(F) F(uint64, now)

PROTEUS_INTERFACE_DEFINE(PTestClock, "test.clock", 1, 0, P_TEST_CLOCK_FUNCTIONS, PROTEUS_NO_TYPES)

/* What imports_get reports about the functions the plugin was given. */
#define P_TEST_LOG_WRITE_PRESENT 1
#define P_TEST_LOG_FLUSH_PRESENT 2
#define P_TEST_CLOCK_PRESENT     4

/* Exported by the test host; the fixtures' constructors call it. */
extern void p_contract_tests_mark(void);

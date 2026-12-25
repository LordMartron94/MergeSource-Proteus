#pragma once

#include <nexus.h>
#include <proteus_plugin_api.h>

/* The interfaces the replacement host publishes. */

#define P_TEST_JOURNAL_IDENTIFIER      "test.journal"
#define P_TEST_JOURNAL_FUNCTIONS(F, I) F(I, void, note, const char *, event)
PROTEUS_INTERFACE_DEFINE(PTestJournal, P_TEST_JOURNAL_IDENTIFIER, 1, 0, P_TEST_JOURNAL_FUNCTIONS, PROTEUS_NO_TYPES)

/*
A build with P_REPLACEMENT_OTHER_SCHEMA takes another type than the host does.
*/
#ifdef P_REPLACEMENT_OTHER_SCHEMA
#  define P_TEST_COUNTER_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, uint32, amount)
#else
#  define P_TEST_COUNTER_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, int32, amount)
#endif
PROTEUS_INTERFACE_DEFINE(PTestCounter, "test.counter", 1, 0, P_TEST_COUNTER_FUNCTIONS, PROTEUS_NO_TYPES)

/*
The counter's next minor version, which only the host's binding declares. A
build with P_REPLACEMENT_OTHER_EXTRA takes another type in the added function.
*/
#ifdef P_REPLACEMENT_OTHER_EXTRA
#  define P_TEST_COUNTER_WIDE_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, int32, amount) F(I, int32, scale, uint32, factor)
#else
#  define P_TEST_COUNTER_WIDE_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, int32, amount) F(I, int32, scale, int32, factor)
#endif
PROTEUS_INTERFACE_DEFINE(PTestCounterWide, "test.counter", 1, 1, P_TEST_COUNTER_WIDE_FUNCTIONS, PROTEUS_NO_TYPES)

/*
Optional to the host, and only some builds provide it.
*/
#define P_TEST_EXTRA_FUNCTIONS(F, I) F(I, int32, answer)
PROTEUS_INTERFACE_DEFINE(PTestExtra, "test.extra", 1, 0, P_TEST_EXTRA_FUNCTIONS, PROTEUS_NO_TYPES)

/*
Exported by the test host; the fixtures' constructors call it.
*/
extern void p_replacement_tests_mark(void);
/*
And their destructors this, when the image leaves the process.
*/
extern void p_replacement_tests_unmapped_mark(void);

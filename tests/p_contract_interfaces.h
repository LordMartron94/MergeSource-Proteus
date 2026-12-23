#pragma once

#include <nexus.h>
#include <proteus_plugin_api.h>

/*
The interfaces the contract host publishes. A fixture built with
P_CONTRACT_NEWER sees one function more in each, as a plugin built against a
later header does; one built with P_CONTRACT_OLDER sees the first only.
*/

#ifdef P_CONTRACT_NEWER
#  define P_TEST_LOG_FUNCTIONS(F, I) F(I, void, write, int32, level, const char *, text) F(I, void, flush)
#  define P_TEST_LOG_MINOR           1
#  define P_TEST_GREETER_FUNCTIONS(F, I)                                                                                                             \
    F(I, int32, greet, const char *, name)                                                                                                           \
    F(I, int32, imports_get) F(I, void, extra, int32, one, int32, two, int32, three, int32, four, int32, five, int32, six, int32, seven, int32, eight)
#  define P_TEST_GREETER_MINOR 2
#elif defined(P_CONTRACT_OLDER)
#  define P_TEST_LOG_FUNCTIONS(F, I)     F(I, void, write, int32, level, const char *, text)
#  define P_TEST_LOG_MINOR               0
#  define P_TEST_GREETER_FUNCTIONS(F, I) F(I, int32, greet, const char *, name)
#  define P_TEST_GREETER_MINOR           0
#else
#  define P_TEST_LOG_FUNCTIONS(F, I)     F(I, void, write, int32, level, const char *, text)
#  define P_TEST_LOG_MINOR               0
#  define P_TEST_GREETER_FUNCTIONS(F, I) F(I, int32, greet, const char *, name) F(I, int32, imports_get)
#  define P_TEST_GREETER_MINOR           1
#endif

PROTEUS_INTERFACE_DEFINE(PTestLog, "test.log", 1, P_TEST_LOG_MINOR, P_TEST_LOG_FUNCTIONS, PROTEUS_NO_TYPES)

PROTEUS_INTERFACE_DEFINE(PTestGreeter, "test.greeter", 1, P_TEST_GREETER_MINOR, P_TEST_GREETER_FUNCTIONS, PROTEUS_NO_TYPES)

#define P_TEST_CLOCK_FUNCTIONS(F, I) F(I, uint64, now)

PROTEUS_INTERFACE_DEFINE(PTestClock, "test.clock", 1, 0, P_TEST_CLOCK_FUNCTIONS, PROTEUS_NO_TYPES)

/*
An interface with named types. A fixture built with P_CONTRACT_SHAPES requires
it, and one further define makes its copy of the header differ from the host's.
*/
#ifdef P_CONTRACT_SCALAR_SIZE
typedef double PTestScalar;
#else
typedef float PTestScalar;
#endif

#ifdef P_CONTRACT_FIELD_ORDER
typedef struct PTestRect {
  float height;
  float width;
} PTestRect;
#elif defined(P_CONTRACT_FIELD_TYPE)
typedef struct PTestRect {
  int32 width;
  float height;
} PTestRect;
#else
typedef struct PTestRect {
  float width;
  float height;
} PTestRect;
#endif

typedef struct PTestCanvas PTestCanvas;

#ifdef P_CONTRACT_FIELD_TYPE
#  define P_TEST_RECT_FIELDS(F) F(PTestRect, int32, width) F(PTestRect, float, height)
#else
/*
The fields are listed in one order; their offsets come from the struct.
*/
#  define P_TEST_RECT_FIELDS(F) F(PTestRect, float, width) F(PTestRect, float, height)
#endif

#ifdef P_CONTRACT_PARAMETER_TYPE
#  define P_TEST_DRAW(F, I) F(I, void, draw, const PTestRect *, rect, int32, scale)
#elif defined(P_CONTRACT_SPACING)
/*
Kept by hand: the same types as below, spaced differently.
*/
#  define P_TEST_DRAW(F, I) F(I, void, draw, const PTestRect *, rect, PTestScalar, scale)
#else
#  define P_TEST_DRAW(F, I) F(I, void, draw, const PTestRect *, rect, PTestScalar, scale)
#endif

#ifdef P_CONTRACT_RETURN_TYPE
#  define P_TEST_COUNT(F, I) F(I, uint32, count, PTestCanvas *, canvas)
#elif defined(P_CONTRACT_PARAMETER_COUNT)
#  define P_TEST_COUNT(F, I) F(I, int32, count, PTestCanvas *, canvas, int32, limit)
#elif defined(P_CONTRACT_FUNCTION_NAME)
#  define P_TEST_COUNT(F, I) F(I, int32, total, PTestCanvas *, canvas)
#else
#  define P_TEST_COUNT(F, I) F(I, int32, count, PTestCanvas *, canvas)
#endif

#define P_TEST_SHAPES_FUNCTIONS(F, I) P_TEST_DRAW(F, I) P_TEST_COUNT(F, I)

#ifdef P_CONTRACT_UNLISTED_TYPE
#  define P_TEST_SHAPES_TYPES(STRUCT, OPAQUE) STRUCT(PTestRect, P_TEST_RECT_FIELDS) OPAQUE(PTestScalar)
#else
#  define P_TEST_SHAPES_TYPES(STRUCT, OPAQUE) STRUCT(PTestRect, P_TEST_RECT_FIELDS) OPAQUE(PTestCanvas) OPAQUE(PTestScalar)
#endif

PROTEUS_INTERFACE_DEFINE(PTestShapes, "test.shapes", 1, 0, P_TEST_SHAPES_FUNCTIONS, P_TEST_SHAPES_TYPES)

/*
What imports_get reports about the functions the plugin was given.
*/
#define P_TEST_LOG_WRITE_PRESENT 1
#define P_TEST_LOG_FLUSH_PRESENT 2
#define P_TEST_CLOCK_PRESENT     4

/*
Exported by the test host; the fixtures' constructors call it.
*/
extern void p_contract_tests_mark(void);

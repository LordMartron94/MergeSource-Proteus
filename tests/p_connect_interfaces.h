#pragma once

#include <nexus.h>
#include <proteus_plugin_api.h>

#include "./p_replacement_interfaces.h" /* The journal and the image marks. */

/*
What one plugin provides and another requires; no host here declares it. A build
with P_CONNECT_OTHER_SCHEMA takes another type, and one with P_CONNECT_MAJOR is
of another major version.
*/
#ifdef P_CONNECT_OTHER_SCHEMA
#  define P_TEST_PEER_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, uint32, amount)
#else
#  define P_TEST_PEER_FUNCTIONS(F, I) F(I, int32, build) F(I, int32, add, int32, amount)
#endif
#ifdef P_CONNECT_MAJOR
#  define P_TEST_PEER_MAJOR 2
#else
#  define P_TEST_PEER_MAJOR 1
#endif
#define P_TEST_PEER_IDENTIFIER "test.peer"
PROTEUS_INTERFACE_DEFINE(PTestPeer, P_TEST_PEER_IDENTIFIER, P_TEST_PEER_MAJOR, 0, P_TEST_PEER_FUNCTIONS, PROTEUS_NO_TYPES)

/*
How the host sees through a consumer to its peer. Both return -1 when the
consumer's table has no such function.
*/
#define P_TEST_PROBE_FUNCTIONS(F, I) F(I, int32, peer_build) F(I, int32, peer_add, int32, amount)
PROTEUS_INTERFACE_DEFINE(PTestProbe, "test.probe", 1, 0, P_TEST_PROBE_FUNCTIONS, PROTEUS_NO_TYPES)

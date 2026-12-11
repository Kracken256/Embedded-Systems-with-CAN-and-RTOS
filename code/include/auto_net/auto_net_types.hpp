#pragma once
// ---------------------------------------------------------------------------
//  Shared automotive-network vocabulary for Volume VII.
//
//  Chapters 33 (FlexRay) and 34 (automotive Ethernet, SOME/IP, DoIP) live in
//  the same namespace `embedded::proto::auto_net`, so they cannot each declare
//  an `AutoNetError`. This header owns the one enumeration; a chapter includes
//  it and adds no codes of its own.
//
//  Enumerators are ordered by the stage that rejected the request, not by
//  severity. `none` is the healthy value and is never returned on failure.
//
//  MISRA C++:2023 intent: explicit underlying type, stable values for logging,
//  no dynamic storage, no exception, no RTTI.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::proto::auto_net {

// The union of the FlexRay, SOME/IP, service-discovery, DoIP, and PAM3 error
// codes. A chapter uses the subset its mechanisms can produce.
enum class AutoNetError : u8 {
  none = 0,
  // FlexRay (Chapter 33)
  bad_frame = 1,
  bad_length = 2,
  bad_crc = 3,
  bad_cycle = 4,
  slot_overrun = 5,
  sync_lost = 6,
  oscillator_range = 7,
  poc_transition = 8,
  startup_failed = 9,
  channel_mismatch = 10,
  // SOME/IP and service discovery (Chapter 34)
  bad_version = 11,
  bad_message_type = 12,
  bad_service = 13,
  bad_method = 14,
  sd_entry = 15,
  sd_ttl = 16,
  // DoIP (Chapter 34)
  doip_version = 17,
  doip_route = 18,
  doip_activation = 19,
  // 100BASE-T1 echo canceller and symbol rate (Chapter 34)
  echo_unconverged = 20,
  symbol_rate = 21,
};

}  // namespace embedded::proto::auto_net
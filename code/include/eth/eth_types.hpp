#pragma once
// ---------------------------------------------------------------------------
//  Shared Ethernet vocabulary for Volumes VI and VII.
//
//  EtherTypes, PHY modes, clock selections, and the MAC address shape are
//  used by the deterministic Ethernet, EtherCAT, PROFINET, TSN, SOME/IP, and
//  gateway chapters. The header locks the names; it does not define a frame,
//  a descriptor ring, or a clock servo.
//
//  MISRA C++:2023 intent: explicit-width types, fixed-capacity value types,
//  no dynamic storage, no exception, no RTTI.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::hal::eth {

// The EtherType is a 16-bit protocol selector on the wire. The values below
// are the ones the book uses; a chapter may add a local constant, but it must
// not redefine one of these.
enum class EtherType : u16 {
  ipv4 = 0x0800u,
  arp = 0x0806u,
  ecat = 0x88A4u,
  profinet = 0x8892u,
  someip = 0x8899u,
  tsn = 0x8100u,
};

// The physical interface. MII is the reference; RMII and RGMII trade pin
// count for clock domains; PAM3 is the single-pair automotive case.
enum class PhyMode : u8 { mii = 0, rmii = 1, rgmii = 2, pam3 = 3 };

// Where the transmit clock comes from. A hardware PTP clock is the only
// selection that can timestamp in the PHY, so the selection is part of the
// determinism class, not a board detail.
enum class ClockSelect : u8 { internal_rc = 0, crystal = 1, ptp_hardware = 2 };

// A MAC address is six octets and no behaviour. The chapters that need a
// comparison or a hash provide it as a free function in their own header.
struct MacAddress {
  std::array<u8, 6> octets{};
};

[[nodiscard]] constexpr bool is_multicast(const MacAddress& address) noexcept {
  return (address.octets[0] & 0x01u) != 0u;
}

inline constexpr u16 kEtherTypeEcat = 0x88A4u;
inline constexpr u16 kEtherTypeProfinet = 0x8892u;
inline constexpr u16 kEtherTypeTsn = 0x8100u;

// A tag is the 32-bit VLAN/TSN tag that the Time-Aware Shaper reads. The
// priority is three bits and the VID is twelve; the remaining bits are the
// tag protocol identifier.
struct VlanTag {
  u16 tpid{0x8100u};
  u8 priority{0};
  u16 vid{0};
};

// The shared error contract for the deterministic-Ethernet chapters. Chapter
// 28 owns the MAC/PHY/DMA codes; later chapters map their own error types when
// they cross the shared base. Values are stable for logging.
enum class EthError : u8 {
  none = 0,
  invalid_frame = 1,
  invalid_length = 2,
  invalid_address = 3,
  invalid_rate = 4,
  unsupported_mode = 5,
  unsupported_rate = 6,
  inexact_clock = 7,
  not_started = 8,
  already_started = 9,
  ring_full = 10,
  ring_empty = 11,
  descriptor_not_pending = 12,
  descriptor_not_complete = 13,
  not_ready = 14,
};

}  // namespace embedded::hal::eth
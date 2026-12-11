#pragma once
// ---------------------------------------------------------------------------
//  Multi-protocol gateway: routing matrix, descriptor rings, latency budget.
//
//  A gateway is not a stack of protocol translators. It is a routing matrix
//  over a fixed set of ports plus fixed-capacity descriptor rings. A frame
//  stays in one buffer; the rings move a 16-byte descriptor that names the
//  buffer slot, the offset, the length, the ingress timestamp, and the source
//  port. No stage copies the payload.
//
//  The design is deliberately integer-only: every latency is in microseconds,
//  every rate is in bit/s, and every ring capacity is a compile-time constant.
//  There is no heap, no exception, no RTTI, no virtual dispatch, and no global
//  mutable state in this header.
//
//  MISRA C++:2023 intent: explicit-width scalars, explicit narrowing, no
//  pointer arithmetic outside array indexing, no magic number without a named
//  constant, gateway operations return Expected, and ring status is a bool.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::proto::gateway {

// ---------------------------------------------------------------------------
//  Protocol and error vocabulary
// ---------------------------------------------------------------------------

// The four protocols of the reference gateway. `any` is a filter wildcard, not
// a wire protocol: a port may not be configured with it.
enum class GatewayProtocol : u8 {
  can_fd = 0,
  ethercat = 1,
  modbus_tcp = 2,
  opc_ua = 3,
  any = 4,
};

[[nodiscard]] constexpr bool gw_protocol_supported(
    GatewayProtocol protocol) noexcept {
  return protocol == GatewayProtocol::can_fd ||
         protocol == GatewayProtocol::ethercat ||
         protocol == GatewayProtocol::modbus_tcp ||
         protocol == GatewayProtocol::opc_ua;
}

// The enumerators are ordered by the stage that rejected the request, not by
// severity. `none` is the only healthy value.
enum class GatewayError : u8 {
  none = 0,
  bad_port = 1,
  duplicate_route = 2,
  unsupported_protocol = 3,
  not_started = 4,
  descriptor_invalid = 5,
  route_not_found = 6,
  table_full = 7,
  ring_full = 8,
  ring_empty = 9,
  latency_exceeded = 10,
  timestamp_stale = 11,
  twin_diverged = 12,
};

// A port is either a producer or a consumer of descriptors. A bidirectional
// port is legal in hardware but the routing matrix still distinguishes the
// ingress and egress directions when a route is added.
enum class GatewayDirection : u8 {
  ingress = 0,
  egress = 1,
  bidirectional = 2,
};

[[nodiscard]] constexpr bool gw_direction_valid(
    GatewayDirection direction) noexcept {
  return direction == GatewayDirection::ingress ||
         direction == GatewayDirection::egress ||
         direction == GatewayDirection::bidirectional;
}

// ---------------------------------------------------------------------------
//  Capacity constants
// ---------------------------------------------------------------------------

inline constexpr usize kGwPortCapacity = 8u;
inline constexpr usize kGwRouteCapacity = 16u;
inline constexpr usize kGwIngressCapacity = 4u;
inline constexpr usize kGwEgressCapacity = 9u;
inline constexpr u16 kGwFrameSlots = static_cast<u16>(32u);
inline constexpr u32 kGwFrameBytes = 2048u;
inline constexpr u16 kGwMaxFrameBytes = static_cast<u16>(2048u);

// ---------------------------------------------------------------------------
//  Descriptor and filter
// ---------------------------------------------------------------------------

// The descriptor is the unit of ownership. `buffer_index` selects a slot in
// the external frame buffer; `offset` and `length` select the frame inside that
// slot. The payload is never part of this structure.
struct GatewayDescriptor {
  u32 timestamp_us{0};
  u32 key{0};
  u16 buffer_index{0};
  u16 offset{0};
  u16 length{0};
  u8 source_port{0};
  GatewayProtocol protocol{GatewayProtocol::can_fd};
};

// A route matches when the protocol is equal (or the filter is a wildcard),
// the key matches under the mask, and the length lies in the inclusive window.
// A zero mask matches every key. The key is protocol-specific: a CAN identifier
// for CAN FD, a slave address and offset for EtherCAT, a unit identifier for
// Modbus TCP, and a writer-group identifier for OPC UA PubSub.
struct GatewayFilter {
  GatewayProtocol protocol{GatewayProtocol::any};
  u32 key{0};
  u32 key_mask{0};
  u16 min_length{0};
  u16 max_length{static_cast<u16>(2048u)};

  [[nodiscard]] constexpr bool matches(
      const GatewayDescriptor& descriptor) const noexcept {
    if (protocol != GatewayProtocol::any && protocol != descriptor.protocol) {
      return false;
    }
    if ((descriptor.key & key_mask) != (key & key_mask)) {
      return false;
    }
    return descriptor.length >= min_length && descriptor.length <= max_length;
  }
};

// The route returned by the matrix. It carries the egress port and the wire
// time the frame will consume there, but not a payload copy.
struct GatewayRoute {
  u32 wire_time_us{0};
  u8 ingress_port{0};
  u8 egress_port{0};
  GatewayProtocol ingress_protocol{GatewayProtocol::can_fd};
  GatewayProtocol egress_protocol{GatewayProtocol::can_fd};
};

// ---------------------------------------------------------------------------
//  Protocol matrix
// ---------------------------------------------------------------------------

// The profile is the only place where a protocol's wire behaviour enters the
// latency calculation. `overhead_bytes` is the framing that the egress adds to
// the payload; `fixed_overhead_us` is the part that does not scale with length,
// such as CAN FD arbitration and the inter-frame space.
struct GwProtocolProfile {
  GatewayProtocol protocol;
  u16 max_payload_bytes;
  u32 bit_rate_hz;
  u16 overhead_bytes;
  u16 fixed_overhead_us;
};

inline constexpr usize kGwProtocolCount = 4u;

inline constexpr std::array<GwProtocolProfile, kGwProtocolCount>
    kGwProtocolProfiles{{
        {GatewayProtocol::can_fd, static_cast<u16>(64u), 5'000'000u,
         static_cast<u16>(16u), static_cast<u16>(25u)},
        {GatewayProtocol::ethercat, static_cast<u16>(1500u), 100'000'000u,
         static_cast<u16>(20u), static_cast<u16>(2u)},
        {GatewayProtocol::modbus_tcp, static_cast<u16>(260u), 100'000'000u,
         static_cast<u16>(61u), static_cast<u16>(0u)},
        {GatewayProtocol::opc_ua, static_cast<u16>(1400u), 100'000'000u,
         static_cast<u16>(65u), static_cast<u16>(0u)},
    }};

[[nodiscard]] constexpr const GwProtocolProfile* gw_profile(
    GatewayProtocol protocol) noexcept {
  for (usize index = 0u; index < kGwProtocolCount; ++index) {
    if (kGwProtocolProfiles[index].protocol == protocol) {
      return &kGwProtocolProfiles[index];
    }
  }
  return nullptr;
}

// Serialisation time on the egress wire, rounded up to the next microsecond.
// The fixed term is added after the division so that short frames still pay
// the arbitration and inter-frame cost that does not depend on length.
[[nodiscard]] constexpr u32 gw_wire_time_us(GatewayProtocol protocol,
                                            u16 payload_bytes) noexcept {
  const GwProtocolProfile* profile = gw_profile(protocol);
  if (profile == nullptr || profile->bit_rate_hz == 0u) {
    return 0u;
  }
  const u64 bits = 8ull * (static_cast<u64>(payload_bytes) +
                           static_cast<u64>(profile->overhead_bytes));
  const u64 rate = static_cast<u64>(profile->bit_rate_hz);
  const u64 serialisation_us = (bits * 1'000'000ull + rate - 1ull) / rate;
  return static_cast<u32>(serialisation_us +
                          static_cast<u64>(profile->fixed_overhead_us));
}

// ---------------------------------------------------------------------------
//  Queueing helpers
// ---------------------------------------------------------------------------

// Mean waiting time of an M/D/1 queue with deterministic service time and a
// utilisation given in permille. The finite-ring worst case is separate and is
// (N - 1) * service_us, because a descriptor can have every other slot ahead
// of it. A utilisation of 1000 permille or more is unstable; the function
// returns the saturated sentinel rather than dividing by zero.
[[nodiscard]] constexpr u32 gw_md1_wait_us(u32 utilisation_permille,
                                           u32 service_us) noexcept {
  if (utilisation_permille == 0u || service_us == 0u) {
    return 0u;
  }
  if (utilisation_permille >= 1000u) {
    return 0xFFFFFFFFu;
  }
  const u64 numerator =
      static_cast<u64>(utilisation_permille) * static_cast<u64>(service_us);
  const u64 denominator =
      2ull * (1000ull - static_cast<u64>(utilisation_permille));
  return static_cast<u32>((numerator + denominator - 1ull) / denominator);
}

// Blocking probability of a finite descriptor ring, modelled as M/M/1/N:
// Poisson arrivals, exponential service, one server, and N places in the
// system. The deterministic-service ring is smoother at the same offered
// load, so this value upper-bounds the loss of M/D/1/N; a capacity accepted
// here is safe for the ring this chapter builds. The result is parts per
// billion, truncated, so a loss below 1 ppb reads 0 rather than pretending to
// a resolution the integer unit does not have.
//
// The stationary distribution of M/M/1/N is p_n = (1 - rho) rho^n /
// (1 - rho^(N+1)); the blocking probability is p_N. The terms and their sum
// are carried in units of 1e-18, and the final quotient is taken in units of
// 1e-9 so that the multiply cannot overflow a 64-bit integer.
[[nodiscard]] constexpr u32 gw_mm1n_loss_ppb(u16 capacity,
                                             u32 offered_load_milli) noexcept {
  if (capacity == 0u) {
    return 1'000'000'000u;
  }
  if (offered_load_milli == 0u) {
    return 0u;
  }
  if (offered_load_milli >= 1000u) {
    return 1'000'000'000u;
  }
  constexpr u64 unit = 1'000'000'000'000'000'000ull;
  const u64 load = static_cast<u64>(offered_load_milli);
  u64 term = unit - (unit / 1000ull) * load;
  u64 sum = term;
  for (u32 n = 1u; n <= static_cast<u32>(capacity); ++n) {
    // term = term * load / 1000, split at the permille denominator so that
    // neither partial product leaves the 64-bit range.
    term = (term / 1000ull) * load + ((term % 1000ull) * load) / 1000ull;
    if (term == 0u) {
      return 0u;
    }
    sum += term;
  }
  const u64 top = term / 1'000'000'000ull;
  const u64 bottom = sum / 1'000'000'000ull;
  if (bottom == 0u) {
    return 1'000'000'000u;
  }
  const u64 loss = (top * 1'000'000'000ull) / bottom;
  if (loss >= 1'000'000'000ull) {
    return 1'000'000'000u;
  }
  return static_cast<u32>(loss);
}

// ---------------------------------------------------------------------------
//  Latency budget
// ---------------------------------------------------------------------------

// The end-to-end budget is the sum of four terms: the wait behind descriptors
// already in the ingress ring, the routing look-up, the wait behind descriptors
// already in the egress ring, and the serialisation time on the wire. Every
// term is a worst case, not an average.
struct LatencyBudget {
  u32 ingress_queue_us{0};
  u32 routing_us{0};
  u32 egress_queue_us{0};
  u32 wire_us{0};

  [[nodiscard]] constexpr u32 total_us() const noexcept {
    return ingress_queue_us + routing_us + egress_queue_us + wire_us;
  }

  [[nodiscard]] constexpr Expected<void, GatewayError> fits(
      u32 deadline_us) const noexcept {
    if (total_us() <= deadline_us) {
      return {};
    }
    return unexpected(GatewayError::latency_exceeded);
  }

  [[nodiscard]] static constexpr u32 md1_queue_us(
      u32 utilisation_permille, u32 service_us) noexcept {
    return gw_md1_wait_us(utilisation_permille, service_us);
  }

  [[nodiscard]] static constexpr u32 finite_ring_worst_us(
      usize capacity, u32 service_us) noexcept {
    if (capacity == 0u) {
      return 0u;
    }
    return static_cast<u32>(static_cast<u64>(capacity - 1u) *
                            static_cast<u64>(service_us));
  }
};

// ---------------------------------------------------------------------------
//  Digital-twin freshness
// ---------------------------------------------------------------------------

// The twin is a time-indexed state estimate. Freshness is the age of the sample
// at the consumer, and divergence is the absolute difference between the twin
// estimate and the plant measurement. Both are checked before a published
// value may be used for a control or a safety decision.
struct GwTwinFreshness {
  u32 max_age_us{0};
  u32 divergence_limit_milli{0};

  [[nodiscard]] constexpr Expected<void, GatewayError> check_age(
      u32 now_us, u32 sample_us) const noexcept {
    if (now_us < sample_us) {
      return unexpected(GatewayError::timestamp_stale);
    }
    if ((now_us - sample_us) > max_age_us) {
      return unexpected(GatewayError::timestamp_stale);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, GatewayError> check_divergence(
      i32 twin_milli, i32 plant_milli) const noexcept {
    i64 difference = static_cast<i64>(twin_milli) -
                     static_cast<i64>(plant_milli);
    if (difference < 0) {
      difference = -difference;
    }
    if (static_cast<u64>(difference) > divergence_limit_milli) {
      return unexpected(GatewayError::twin_diverged);
    }
    return {};
  }
};

// ---------------------------------------------------------------------------
//  Fixed-capacity descriptor ring
// ---------------------------------------------------------------------------

template <usize Capacity>
class GwRing {
  static_assert(Capacity > 0u, "GwRing capacity must be positive");

 public:
  [[nodiscard]] constexpr bool push(
      const GatewayDescriptor& descriptor) noexcept {
    if (full()) {
      return false;
    }
    slots_[tail_] = descriptor;
    tail_ = (tail_ + 1u) % Capacity;
    ++count_;
    return true;
  }

  [[nodiscard]] constexpr bool pop(GatewayDescriptor& descriptor) noexcept {
    if (empty()) {
      return false;
    }
    descriptor = slots_[head_];
    head_ = (head_ + 1u) % Capacity;
    --count_;
    return true;
  }

  [[nodiscard]] constexpr bool pop() noexcept {
    if (empty()) {
      return false;
    }
    head_ = (head_ + 1u) % Capacity;
    --count_;
    return true;
  }

  [[nodiscard]] constexpr const GatewayDescriptor* front() const noexcept {
    if (empty()) {
      return nullptr;
    }
    return &slots_[head_];
  }

  [[nodiscard]] constexpr bool empty() const noexcept { return count_ == 0u; }
  [[nodiscard]] constexpr bool full() const noexcept {
    return count_ == Capacity;
  }
  [[nodiscard]] constexpr usize size() const noexcept { return count_; }
  [[nodiscard]] constexpr usize capacity() const noexcept { return Capacity; }

 private:
  std::array<GatewayDescriptor, Capacity> slots_{};
  usize head_{0};
  usize tail_{0};
  usize count_{0};
};

// ---------------------------------------------------------------------------
//  Routing matrix
// ---------------------------------------------------------------------------

struct GatewayPort {
  GatewayProtocol protocol{GatewayProtocol::can_fd};
  GatewayDirection direction{GatewayDirection::ingress};
  u32 bit_rate_hz{0};
  bool configured{false};
};

class GatewayMatrix {
 private:
  struct Entry {
    GatewayRoute route{};
    GatewayFilter filter{};
  };

 public:
  constexpr GatewayMatrix() noexcept = default;

  // A port is configured once. Repeating the same configuration is idempotent;
  // changing it returns `bad_port` because existing routes would silently
  // change meaning.
  [[nodiscard]] constexpr Expected<void, GatewayError> add_port(
      u8 id, GatewayProtocol protocol, GatewayDirection direction,
      u32 bit_rate_hz) noexcept {
    if (id >= kGwPortCapacity || bit_rate_hz == 0u ||
        !gw_direction_valid(direction)) {
      return unexpected(GatewayError::bad_port);
    }
    if (!gw_protocol_supported(protocol)) {
      return unexpected(GatewayError::unsupported_protocol);
    }
    GatewayPort& entry = ports_[id];
    if (entry.configured) {
      if (entry.protocol == protocol && entry.direction == direction &&
          entry.bit_rate_hz == bit_rate_hz) {
        return {};
      }
      return unexpected(GatewayError::bad_port);
    }
    entry = GatewayPort{protocol, direction, bit_rate_hz, true};
    ++port_count_;
    return {};
  }

  // A route is keyed by the ingress port and the filter. Two entries with the
  // same ingress and the same filter would be ambiguous, so the second is
  // rejected as `duplicate_route`. The egress port may differ only with a
  // different filter.
  [[nodiscard]] constexpr Expected<void, GatewayError> add_route(
      u8 ingress, u8 egress, const GatewayFilter& filter) noexcept {
    const GatewayPort* in = port(ingress);
    const GatewayPort* out = port(egress);
    if (in == nullptr || out == nullptr) {
      return unexpected(GatewayError::bad_port);
    }
    if (in->direction == GatewayDirection::egress ||
        out->direction == GatewayDirection::ingress || ingress == egress) {
      return unexpected(GatewayError::bad_port);
    }
    if (filter.protocol != GatewayProtocol::any) {
      if (!gw_protocol_supported(filter.protocol)) {
        return unexpected(GatewayError::unsupported_protocol);
      }
      if (filter.protocol != in->protocol) {
        return unexpected(GatewayError::bad_port);
      }
    }
    if (filter.min_length > filter.max_length) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    for (usize index = 0u; index < route_count_; ++index) {
      if (routes_[index].route.ingress_port == ingress &&
          same_filter(routes_[index].filter, filter)) {
        return unexpected(GatewayError::duplicate_route);
      }
    }
    if (route_count_ >= kGwRouteCapacity) {
      return unexpected(GatewayError::table_full);
    }
    Entry& entry = routes_[route_count_];
    entry.route = GatewayRoute{0u, ingress, egress, in->protocol,
                               out->protocol};
    entry.filter = filter;
    ++route_count_;
    return {};
  }

  // First match wins. The table is small and insertion-ordered, so the scan is
  // bounded by kGwRouteCapacity; the chapter prices that scan at 20 cycles per
  // entry on the 170 MHz reference core.
  [[nodiscard]] constexpr Expected<GatewayRoute, GatewayError> route(
      const GatewayDescriptor& descriptor) const noexcept {
    if (!gw_protocol_supported(descriptor.protocol)) {
      return unexpected(GatewayError::unsupported_protocol);
    }
    const GatewayPort* in = port(descriptor.source_port);
    if (in == nullptr || in->direction == GatewayDirection::egress) {
      return unexpected(GatewayError::bad_port);
    }
    if (in->protocol != descriptor.protocol) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    const GwProtocolProfile* profile = gw_profile(descriptor.protocol);
    if (profile == nullptr || descriptor.length == 0u ||
        descriptor.length > profile->max_payload_bytes) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    for (usize index = 0u; index < route_count_; ++index) {
      const Entry& entry = routes_[index];
      if (entry.route.ingress_port != descriptor.source_port) {
        continue;
      }
      if (!entry.filter.matches(descriptor)) {
        continue;
      }
      const GwProtocolProfile* egress_profile =
          gw_profile(entry.route.egress_protocol);
      if (egress_profile == nullptr) {
        continue;
      }
      if (descriptor.length > egress_profile->max_payload_bytes) {
        return unexpected(GatewayError::descriptor_invalid);
      }
      GatewayRoute result = entry.route;
      result.wire_time_us =
          gw_wire_time_us(entry.route.egress_protocol, descriptor.length);
      return result;
    }
    return unexpected(GatewayError::route_not_found);
  }

  [[nodiscard]] constexpr const GatewayPort* port(u8 id) const noexcept {
    if (id >= kGwPortCapacity) {
      return nullptr;
    }
    const GatewayPort& entry = ports_[id];
    return entry.configured ? &entry : nullptr;
  }

  [[nodiscard]] constexpr usize port_count() const noexcept {
    return port_count_;
  }
  [[nodiscard]] constexpr usize route_count() const noexcept {
    return route_count_;
  }

 private:
  [[nodiscard]] static constexpr bool same_filter(
      const GatewayFilter& left, const GatewayFilter& right) noexcept {
    return left.protocol == right.protocol && left.key == right.key &&
           left.key_mask == right.key_mask &&
           left.min_length == right.min_length &&
           left.max_length == right.max_length;
  }

  std::array<GatewayPort, kGwPortCapacity> ports_{};
  std::array<Entry, kGwRouteCapacity> routes_{};
  usize port_count_{0};
  usize route_count_{0};
};

// ---------------------------------------------------------------------------
//  Gateway state machine and descriptor path
// ---------------------------------------------------------------------------

enum class GatewayState : u8 {
  idle = 0,
  running = 1,
  draining = 2,
  halted = 3,
};

// The gateway owns the descriptors between ingress() and egress(). The payload
// buffer belongs to the external pool; the gateway only moves indices. A slow
// egress port never back-pressures ingress(): service() drops the descriptor
// when the egress ring is full, increments egress_drops(), and returns
// ring_full. The ingress ring therefore keeps its own bounded occupancy.
class ProtocolGateway {
 public:
  constexpr explicit ProtocolGateway(
      const GatewayMatrix& matrix) noexcept
      : matrix_(matrix) {}

  [[nodiscard]] constexpr Expected<void, GatewayError> start() noexcept {
    if (state_ == GatewayState::running) {
      return {};
    }
    if (state_ != GatewayState::idle && state_ != GatewayState::halted) {
      return unexpected(GatewayError::not_started);
    }
    state_ = GatewayState::running;
    return {};
  }

  // A graceful stop finishes the descriptors already accepted. The state
  // becomes idle as soon as the ingress ring drains.
  [[nodiscard]] constexpr Expected<void, GatewayError> stop() noexcept {
    if (state_ != GatewayState::running) {
      return unexpected(GatewayError::not_started);
    }
    state_ = ingress_.empty() ? GatewayState::idle
                              : GatewayState::draining;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, GatewayError> halt() noexcept {
    if (state_ == GatewayState::idle) {
      return unexpected(GatewayError::not_started);
    }
    state_ = GatewayState::halted;
    return {};
  }

  // The clock is stored, not read from a global. Monotonicity is enforced here
  // so a timestamp that appears to come from the future is rejected before it
  // can produce a negative latency.
  [[nodiscard]] constexpr Expected<void, GatewayError> advance(
      u32 now_us) noexcept {
    if (now_us < now_us_) {
      return unexpected(GatewayError::timestamp_stale);
    }
    now_us_ = now_us;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, GatewayError> ingress(
      const GatewayDescriptor& descriptor) noexcept {
    if (state_ != GatewayState::running) {
      return unexpected(GatewayError::not_started);
    }
    const GatewayPort* port = matrix_.port(descriptor.source_port);
    if (port == nullptr ||
        port->direction == GatewayDirection::egress) {
      return unexpected(GatewayError::bad_port);
    }
    if (port->protocol != descriptor.protocol) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    if (descriptor.length == 0u ||
        descriptor.length > kGwMaxFrameBytes ||
        descriptor.buffer_index >= kGwFrameSlots) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    const u32 end = static_cast<u32>(descriptor.offset) +
                    static_cast<u32>(descriptor.length);
    if (end > kGwFrameBytes) {
      return unexpected(GatewayError::descriptor_invalid);
    }
    if (!ingress_.push(descriptor)) {
      ++ingress_drops_;
      return unexpected(GatewayError::ring_full);
    }
    return {};
  }

  // Route one descriptor from the ingress ring to the egress ring. The
  // payload is untouched; only the descriptor changes ring. Every rejection
  // consumes the ingress descriptor, because a gateway that keeps a frame it
  // cannot route is a head-of-line block.
  [[nodiscard]] constexpr Expected<void, GatewayError> service() noexcept {
    if (state_ == GatewayState::idle || state_ == GatewayState::halted) {
      return unexpected(GatewayError::not_started);
    }
    if (ingress_.empty()) {
      if (state_ == GatewayState::draining) {
        state_ = GatewayState::idle;
      }
      return unexpected(GatewayError::ring_empty);
    }
    const GatewayDescriptor descriptor = *ingress_.front();
    const auto routed = matrix_.route(descriptor);
    if (!routed.has_value()) {
      static_cast<void>(ingress_.pop());
      ++unrouted_;
      return unexpected(routed.error());
    }
    if (egress_.full()) {
      static_cast<void>(ingress_.pop());
      ++egress_drops_;
      return unexpected(GatewayError::ring_full);
    }
    if (now_us_ < descriptor.timestamp_us) {
      static_cast<void>(ingress_.pop());
      ++stale_;
      return unexpected(GatewayError::timestamp_stale);
    }
    if (!egress_.push(descriptor)) {
      static_cast<void>(ingress_.pop());
      ++egress_drops_;
      return unexpected(GatewayError::ring_full);
    }
    static_cast<void>(ingress_.pop());
    ++routed_;
    last_latency_us_ = (now_us_ - descriptor.timestamp_us) +
                       routed.value().wire_time_us;
    if (state_ == GatewayState::draining && ingress_.empty()) {
      state_ = GatewayState::idle;
    }
    return {};
  }

  // The egress adapter inspects the head with peek_egress(), starts the
  // transfer from the arena, and calls egress() only when the wire completes.
  // Holding the slot for the whole service time keeps the ring's capacity
  // equal to the number of descriptors in the system, so the worst wait is
  // (Capacity - 1) * S and not Capacity * S.
  [[nodiscard]] constexpr const GatewayDescriptor* peek_egress() const noexcept {
    return egress_.front();
  }

  // Release the head descriptor after its transfer completes. The caller has
  // already read the fields through peek_egress(); the returned copy is for
  // accounting and for a consumer that dequeues without a separate peek.
  [[nodiscard]] constexpr Expected<GatewayDescriptor, GatewayError> egress()
      noexcept {
    if (egress_.empty()) {
      return unexpected(GatewayError::ring_empty);
    }
    GatewayDescriptor descriptor{};
    if (!egress_.pop(descriptor)) {
      return unexpected(GatewayError::ring_empty);
    }
    return descriptor;
  }

  [[nodiscard]] constexpr GatewayState state() const noexcept {
    return state_;
  }
  [[nodiscard]] constexpr usize ingress_size() const noexcept {
    return ingress_.size();
  }
  [[nodiscard]] constexpr usize egress_size() const noexcept {
    return egress_.size();
  }
  [[nodiscard]] constexpr u32 ingress_drops() const noexcept {
    return ingress_drops_;
  }
  [[nodiscard]] constexpr u32 egress_drops() const noexcept {
    return egress_drops_;
  }
  [[nodiscard]] constexpr u32 unrouted() const noexcept { return unrouted_; }
  [[nodiscard]] constexpr u32 stale_drops() const noexcept { return stale_; }
  [[nodiscard]] constexpr u32 dropped() const noexcept {
    return ingress_drops_ + egress_drops_ + unrouted_ + stale_;
  }
  [[nodiscard]] constexpr u32 routed() const noexcept { return routed_; }
  [[nodiscard]] constexpr u32 last_latency_us() const noexcept {
    return last_latency_us_;
  }
  [[nodiscard]] constexpr u32 now_us() const noexcept { return now_us_; }

 private:
  const GatewayMatrix& matrix_;
  GwRing<kGwIngressCapacity> ingress_{};
  GwRing<kGwEgressCapacity> egress_{};
  GatewayState state_{GatewayState::idle};
  u32 now_us_{0};
  u32 ingress_drops_{0};
  u32 egress_drops_{0};
  u32 unrouted_{0};
  u32 stale_{0};
  u32 routed_{0};
  u32 last_latency_us_{0};
};

}  // namespace embedded::proto::gateway
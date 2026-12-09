#pragma once
// ---------------------------------------------------------------------------
//  ch16_canopen_stack.hpp — CiA 301 object dictionary, NMT, PDO, and SDO
//  machinery for Chapter 16.
//
//  Four collaborating pieces, each with one testable invariant:
//
//    ObjectDictionary — a sorted, fixed-capacity table. Every access is a
//        binary search and every write must fit the declared bit length.
//    NmtController — the state machine is a pure, total function of
//        (state, command); heartbeat production and monitoring use wrap-safe
//        u32 time arithmetic.
//    PdoServer — a mapping is accepted only in pre-operational state and only
//        when every entry exists, matches the object's length, is accessible
//        in the transfer direction, and the payload fits 64 bits.
//    SdoServer — expedited (<= 4 bytes) and segmented transfers with toggle
//        tracking and CiA 301 abort codes; the dictionary caps objects at
//        64 bits, so a segmented transfer is at most two segments.
//
//  MISRA C++:2023 intent: no dynamic storage, no exceptions, no RTTI, no
//  virtual dispatch, explicit narrowing conversions, no const_cast, and no
//  reinterpret_cast. All capacity is fixed at compile time.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "can/frame.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "proto/canopen_types.hpp"

namespace embedded::proto::canopen {

// ===========================================================================
//  Object dictionary
// ===========================================================================

enum class OdError : u8 {
  too_many_objects,
  invalid_descriptor,
  unordered_entries,
  unknown_object,
  read_not_allowed,
  write_not_allowed,
  value_out_of_range,
};

// Mask that keeps the low `bit_length` bits; 64 keeps everything.
[[nodiscard]] constexpr u64 fitted_mask(u8 bit_length) noexcept {
  if (bit_length >= 64u) {
    return ~u64{0};
  }
  return static_cast<u64>((u64{1} << bit_length) - 1u);
}

class ObjectDictionary {
 public:
  static constexpr usize kMaxObjects = 64u;

  struct Descriptor {
    u16 index{0};
    u8 sub_index{0};
    u8 bit_length{0};
    OdAccess access{OdAccess::read_only};

    [[nodiscard]] constexpr bool readable() const noexcept {
      return access == OdAccess::read_only || access == OdAccess::read_write ||
             access == OdAccess::constant;
    }

    [[nodiscard]] constexpr bool writable() const noexcept {
      return access == OdAccess::write_only || access == OdAccess::read_write;
    }
  };

  constexpr ObjectDictionary() noexcept = default;

  // The span must be sorted strictly by (index, sub-index). Each entry's data
  // must point to at least (bit_length + 7) / 8 readable bytes; the initial
  // value is copied into the dictionary, which owns the single source of truth
  // from then on.
  [[nodiscard]] static Expected<ObjectDictionary, OdError> build(
      std::span<const OdEntry> entries) noexcept {
    if (entries.size() > kMaxObjects) {
      return unexpected(OdError::too_many_objects);
    }
    ObjectDictionary dict{};
    for (usize i = 0u; i < entries.size(); ++i) {
      const OdEntry& entry = entries[i];
      if (!entry.valid()) {
        return unexpected(OdError::invalid_descriptor);
      }
      if (i > 0u && !precedes(entries[i - 1u], entry)) {
        return unexpected(OdError::unordered_entries);
      }
      dict.descriptors_[i] = Descriptor{entry.index, entry.sub_index,
                                        entry.bit_length, entry.access};
      dict.values_[i] = load_bits(entry.data, entry.bit_length);
    }
    dict.count_ = entries.size();
    return dict;
  }

  [[nodiscard]] constexpr usize size() const noexcept { return count_; }

  [[nodiscard]] bool contains(u16 index, u8 sub_index) const noexcept {
    const usize slot = find_slot(index, sub_index);
    return hit(slot, index, sub_index);
  }

  [[nodiscard]] Expected<Descriptor, OdError> describe(
      u16 index, u8 sub_index) const noexcept {
    const usize slot = find_slot(index, sub_index);
    if (!hit(slot, index, sub_index)) {
      return unexpected(OdError::unknown_object);
    }
    return descriptors_[slot];
  }

  [[nodiscard]] Expected<u64, OdError> read(u16 index,
                                            u8 sub_index) const noexcept {
    const usize slot = find_slot(index, sub_index);
    if (!hit(slot, index, sub_index)) {
      return unexpected(OdError::unknown_object);
    }
    if (!descriptors_[slot].readable()) {
      return unexpected(OdError::read_not_allowed);
    }
    return values_[slot];
  }

  [[nodiscard]] Expected<void, OdError> write(u16 index, u8 sub_index,
                                              u64 value) noexcept {
    const usize slot = find_slot(index, sub_index);
    if (!hit(slot, index, sub_index)) {
      return unexpected(OdError::unknown_object);
    }
    if (!descriptors_[slot].writable()) {
      return unexpected(OdError::write_not_allowed);
    }
    if ((value & ~fitted_mask(descriptors_[slot].bit_length)) != 0u) {
      return unexpected(OdError::value_out_of_range);
    }
    values_[slot] = value;
    return Expected<void, OdError>{};
  }

 private:
  [[nodiscard]] static constexpr bool precedes(const OdEntry& lhs,
                                               const OdEntry& rhs) noexcept {
    if (lhs.index != rhs.index) {
      return lhs.index < rhs.index;
    }
    return lhs.sub_index < rhs.sub_index;
  }

  [[nodiscard]] static constexpr u64 load_bits(const u8* data,
                                               u8 bit_length) noexcept {
    const usize bytes = (static_cast<usize>(bit_length) + 7u) / 8u;
    u64 value = 0u;
    for (usize i = 0u; i < bytes; ++i) {
      value |= static_cast<u64>(data[i]) << (8u * i);
    }
    return value & fitted_mask(bit_length);
  }

  [[nodiscard]] constexpr usize find_slot(u16 index,
                                          u8 sub_index) const noexcept {
    usize low = 0u;
    usize high = count_;
    while (low < high) {
      const usize mid = low + ((high - low) / 2u);
      const Descriptor& probe = descriptors_[mid];
      if (probe.index < index ||
          (probe.index == index && probe.sub_index < sub_index)) {
        low = mid + 1u;
      } else {
        high = mid;
      }
    }
    return low;
  }

  [[nodiscard]] constexpr bool hit(usize slot, u16 index,
                                   u8 sub_index) const noexcept {
    return slot < count_ && descriptors_[slot].index == index &&
           descriptors_[slot].sub_index == sub_index;
  }

  std::array<Descriptor, kMaxObjects> descriptors_{};
  std::array<u64, kMaxObjects> values_{};
  usize count_{0};
};

// ===========================================================================
//  NMT state machine, heartbeat producer, heartbeat consumer
// ===========================================================================

enum class NmtError : u8 {
  illegal_command,
  not_addressed,
  not_ready,
  heartbeat_disabled,
  invalid_configuration,
  no_free_slot,
  not_watched,
};

enum class HeartbeatStatus : u8 {
  unknown,
  alive,
  timed_out,
};

// State bytes as transmitted on 0x700 + node.
inline constexpr u8 kBootUpByte = 0x00u;
inline constexpr u8 kStoppedByte = 0x04u;
inline constexpr u8 kOperationalByte = 0x05u;
inline constexpr u8 kPreOperationalByte = 0x7Fu;

class NmtController {
 public:
  static constexpr u16 kNmtCobId = 0x000u;
  static constexpr u16 kHeartbeatBase = 0x700u;
  static constexpr usize kMaxWatchedNodes = 4u;

  explicit constexpr NmtController(u8 node_id) noexcept : node_id_{node_id} {}

  [[nodiscard]] constexpr u8 node_id() const noexcept { return node_id_; }
  [[nodiscard]] constexpr NmtState state() const noexcept { return state_; }
  [[nodiscard]] constexpr bool boot_up_pending() const noexcept {
    return boot_up_pending_;
  }
  [[nodiscard]] constexpr bool heartbeat_enabled() const noexcept {
    return heartbeat_period_ms_ != 0u;
  }

  // initialising -> pre-operational. The application calls this only after the
  // object dictionary and the PDO configuration are ready; a boot-up message
  // is then owed on the heartbeat COB-ID.
  void finish_initialisation() noexcept {
    if (state_ == NmtState::initialising) {
      state_ = NmtState::pre_operational;
      boot_up_pending_ = true;
    }
  }

  [[nodiscard]] static Expected<NmtCommand, NmtError> decode(u8 raw) noexcept {
    switch (raw) {
      case 0x01u: return NmtCommand::start_remote_node;
      case 0x02u: return NmtCommand::stop_remote_node;
      case 0x80u: return NmtCommand::enter_pre_operational;
      case 0x81u: return NmtCommand::reset_node;
      case 0x82u: return NmtCommand::reset_communication;
      default: return unexpected(NmtError::illegal_command);
    }
  }

  // Total function: defined for every (state, command) pair, including the
  // pairs that apply() refuses to execute from initialising.
  [[nodiscard]] static constexpr NmtState transition(NmtState state,
                                                     NmtCommand command) noexcept {
    switch (command) {
      case NmtCommand::start_remote_node:
        return state == NmtState::initialising ? NmtState::initialising
                                               : NmtState::operational;
      case NmtCommand::stop_remote_node:
        return state == NmtState::initialising ? NmtState::initialising
                                               : NmtState::stopped;
      case NmtCommand::enter_pre_operational:
        return state == NmtState::initialising ? NmtState::initialising
                                               : NmtState::pre_operational;
      case NmtCommand::reset_node:
      case NmtCommand::reset_communication:
        return NmtState::pre_operational;
    }
    return state;
  }

  // A broadcast (target 0) or a command addressed to this node; anything else
  // is not addressed and leaves the state untouched.
  [[nodiscard]] Expected<void, NmtError> apply(NmtCommand command,
                                               u8 target_node) noexcept {
    if (target_node != node_id_ && target_node != 0u) {
      return unexpected(NmtError::not_addressed);
    }
    if (state_ == NmtState::initialising) {
      return unexpected(NmtError::not_ready);
    }
    state_ = transition(state_, command);
    switch (command) {
      case NmtCommand::reset_node:
      case NmtCommand::reset_communication:
        boot_up_pending_ = true;
        if (command == NmtCommand::reset_communication) {
          // 0x1017 is a communication parameter and is restored to its reset
          // value, which disables heartbeat production.
          heartbeat_period_ms_ = 0u;
          elapsed_ms_ = 0u;
        }
        break;
      default:
        break;
    }
    return Expected<void, NmtError>{};
  }

  [[nodiscard]] Expected<void, NmtError> apply_frame(
      const can::Frame& frame) noexcept {
    if (frame.id != can::Id::standard(kNmtCobId) || frame.size() < 2u) {
      return unexpected(NmtError::illegal_command);
    }
    const auto command = decode(static_cast<u8>(frame.data[0]));
    if (!command.has_value()) {
      return unexpected(NmtError::illegal_command);
    }
    return apply(command.value(), static_cast<u8>(frame.data[1]));
  }

  // --- heartbeat producer --------------------------------------------------

  [[nodiscard]] Expected<void, NmtError> configure_heartbeat(
      u16 period_ms) noexcept {
    if (period_ms == 0u) {
      return unexpected(NmtError::heartbeat_disabled);
    }
    if (state_ == NmtState::initialising) {
      return unexpected(NmtError::not_ready);
    }
    heartbeat_period_ms_ = period_ms;
    elapsed_ms_ = 0u;
    return Expected<void, NmtError>{};
  }

  void advance(u32 delta_ms) noexcept {
    elapsed_ms_ += static_cast<u64>(delta_ms);
  }

  [[nodiscard]] bool heartbeat_due() const noexcept {
    if (boot_up_pending_) {
      return true;
    }
    if (!heartbeat_enabled()) {
      return false;
    }
    return elapsed_ms_ >= static_cast<u64>(heartbeat_period_ms_);
  }

  [[nodiscard]] u8 heartbeat_byte() const noexcept {
    if (boot_up_pending_) {
      return kBootUpByte;
    }
    switch (state_) {
      case NmtState::stopped: return kStoppedByte;
      case NmtState::operational: return kOperationalByte;
      case NmtState::pre_operational: return kPreOperationalByte;
      case NmtState::initialising: return kBootUpByte;
    }
    return kBootUpByte;
  }

  [[nodiscard]] can::Frame take_heartbeat() noexcept {
    can::Frame frame{};
    frame.id = can::Id::standard(
        static_cast<u16>(kHeartbeatBase + static_cast<u16>(node_id_)));
    frame.dlc = can::Dlc::d1;
    frame.data[0] = static_cast<std::byte>(heartbeat_byte());
    elapsed_ms_ = 0u;
    boot_up_pending_ = false;
    return frame;
  }

  // --- heartbeat consumer --------------------------------------------------

  [[nodiscard]] static Expected<NmtState, NmtError> decode_state_byte(
      u8 raw) noexcept {
    switch (raw) {
      case kBootUpByte: return NmtState::pre_operational;
      case kStoppedByte: return NmtState::stopped;
      case kOperationalByte: return NmtState::operational;
      case kPreOperationalByte: return NmtState::pre_operational;
      default: return unexpected(NmtError::illegal_command);
    }
  }

  // period_ms * factor is the monitoring window. Keep the product below 2^31
  // so that the wrap-safe subtraction below cannot alias across a full wrap.
  [[nodiscard]] Expected<void, NmtError> watch(u8 node, u16 period_ms,
                                               u16 factor) noexcept {
    if (node == 0u || period_ms == 0u || factor == 0u) {
      return unexpected(NmtError::invalid_configuration);
    }
    usize target = kMaxWatchedNodes;
    for (usize i = 0u; i < watch_count_; ++i) {
      if (watches_[i].node == node) {
        target = i;
        break;
      }
    }
    if (target == kMaxWatchedNodes) {
      if (watch_count_ >= kMaxWatchedNodes) {
        return unexpected(NmtError::no_free_slot);
      }
      target = watch_count_;
      ++watch_count_;
      watches_[target].seen = false;
    }
    watches_[target].node = node;
    watches_[target].period_ms = period_ms;
    watches_[target].factor = factor;
    return Expected<void, NmtError>{};
  }

  [[nodiscard]] Expected<void, NmtError> observe(u8 node, NmtState state,
                                                 u32 now_ms) noexcept {
    for (usize i = 0u; i < watch_count_; ++i) {
      if (watches_[i].node == node) {
        watches_[i].last_seen_ms = now_ms;
        watches_[i].seen = true;
        watches_[i].last_state = state;
        return Expected<void, NmtError>{};
      }
    }
    return unexpected(NmtError::not_watched);
  }

  [[nodiscard]] Expected<void, NmtError> observe_frame(
      const can::Frame& frame, u32 now_ms) noexcept {
    const u32 raw = frame.id.raw();
    if (frame.id.is_extended() || raw < static_cast<u32>(kHeartbeatBase) ||
        raw >= static_cast<u32>(kHeartbeatBase) + 128u ||
        frame.size() < 1u) {
      return unexpected(NmtError::illegal_command);
    }
    const u8 node = static_cast<u8>(raw - static_cast<u32>(kHeartbeatBase));
    const auto state = decode_state_byte(static_cast<u8>(frame.data[0]));
    if (!state.has_value()) {
      return unexpected(NmtError::illegal_command);
    }
    return observe(node, state.value(), now_ms);
  }

  // A node is declared timed out only after the window has elapsed; exactly at
  // the window boundary it is still alive.
  [[nodiscard]] Expected<HeartbeatStatus, NmtError> poll(
      u8 node, u32 now_ms) const noexcept {
    for (usize i = 0u; i < watch_count_; ++i) {
      const Watch& entry = watches_[i];
      if (entry.node != node) {
        continue;
      }
      if (!entry.seen) {
        return HeartbeatStatus::unknown;
      }
      const u32 window =
          static_cast<u32>(entry.period_ms) * static_cast<u32>(entry.factor);
      const u32 elapsed = now_ms - entry.last_seen_ms;  // wrap-safe
      return elapsed > window ? HeartbeatStatus::timed_out
                              : HeartbeatStatus::alive;
    }
    return unexpected(NmtError::not_watched);
  }

 private:
  struct Watch {
    u8 node{0};
    u16 period_ms{0};
    u16 factor{0};
    u32 last_seen_ms{0};
    bool seen{false};
    NmtState last_state{NmtState::initialising};
  };

  u8 node_id_{0};
  NmtState state_{NmtState::initialising};
  bool boot_up_pending_{false};
  u16 heartbeat_period_ms_{0};
  u64 elapsed_ms_{0};
  std::array<Watch, kMaxWatchedNodes> watches_{};
  usize watch_count_{0};
};

// ===========================================================================
//  PDO server
// ===========================================================================

enum class PdoDirection : u8 {
  transmit,  // TPDO: the node produces the frame; mapped objects are read
  receive,   // RPDO: the node consumes the frame; mapped objects are written
};

enum class PdoError : u8 {
  invalid_number,
  wrong_state,
  invalid_mapping,
  invalid_transmission_type,
  payload_exceeds_8_bytes,
  unknown_object,
  object_not_readable,
  object_not_writable,
  length_mismatch,
  duplicate_entry,
  not_configured,
  not_operational,
  disabled,
  inhibit_active,
  unknown_cob_id,
  frame_length_mismatch,
  value_out_of_range,
};

struct PdoConfig {
  PdoMapping mapping{};
  u16 cob_id{0u};              // 0 selects the pre-defined connection set
  u8 transmission_type{255u};  // 0..240 synchronous, 254/255 event
  u16 inhibit_ms{0u};
  bool enabled{true};
};

class PdoServer {
 public:
  static constexpr u8 kPdoCount = 4u;
  static constexpr u16 kMaxPayloadBits = 64u;

  explicit constexpr PdoServer(ObjectDictionary& od, u8 node_id) noexcept
      : od_{&od}, node_id_{node_id} {}

  // TPDO n: 0x180 + 0x100 * n + node; RPDO n: 0x200 + 0x100 * n + node.
  [[nodiscard]] static constexpr u16 default_cob_id(PdoDirection direction,
                                                    u8 number,
                                                    u8 node_id) noexcept {
    const u32 base = direction == PdoDirection::transmit ? 0x180u : 0x200u;
    return static_cast<u16>(base + (0x100u * static_cast<u32>(number)) +
                            static_cast<u32>(node_id));
  }

  // Mapping may only change while the node is pre-operational; the complete
  // validation happens here so that transmit() and receive() cannot fail for
  // a configured PDO.
  [[nodiscard]] Expected<void, PdoError> configure(PdoDirection direction,
                                                   u8 number,
                                                   const PdoConfig& config,
                                                   NmtState state) noexcept {
    if (number >= kPdoCount) {
      return unexpected(PdoError::invalid_number);
    }
    if (state != NmtState::pre_operational) {
      return unexpected(PdoError::wrong_state);
    }
    if (config.mapping.count == 0u || !config.mapping.valid()) {
      return unexpected(PdoError::invalid_mapping);
    }
    if (config.mapping.total_bits() > kMaxPayloadBits) {
      return unexpected(PdoError::payload_exceeds_8_bytes);
    }
    const u8 type = config.transmission_type;
    if (!(type <= 240u || type == 254u || type == 255u)) {
      return unexpected(PdoError::invalid_transmission_type);
    }
    for (usize i = 0u; i < static_cast<usize>(config.mapping.count); ++i) {
      const PdoMappingEntry& entry = config.mapping.entries[i];
      const auto descriptor = od_->describe(entry.index, entry.sub_index);
      if (!descriptor.has_value()) {
        return unexpected(PdoError::unknown_object);
      }
      if (descriptor.value().bit_length != entry.bit_length) {
        return unexpected(PdoError::length_mismatch);
      }
      if (direction == PdoDirection::transmit) {
        if (!descriptor.value().readable()) {
          return unexpected(PdoError::object_not_readable);
        }
      } else {
        if (!descriptor.value().writable()) {
          return unexpected(PdoError::object_not_writable);
        }
      }
      for (usize j = 0u; j < i; ++j) {
        if (config.mapping.entries[j].index == entry.index &&
            config.mapping.entries[j].sub_index == entry.sub_index) {
          return unexpected(PdoError::duplicate_entry);
        }
      }
    }
    Slot& slot = slot_for(direction, number);
    slot.config = config;
    if (slot.config.cob_id == 0u) {
      slot.config.cob_id = default_cob_id(direction, number, node_id_);
    }
    slot.configured = true;
    slot.ever_sent = false;
    slot.last_tx_ms = 0u;
    return Expected<void, PdoError>{};
  }

  [[nodiscard]] bool configured(PdoDirection direction,
                                u8 number) const noexcept {
    return number < kPdoCount && slot_for(direction, number).configured;
  }

  [[nodiscard]] Expected<PdoConfig, PdoError> configuration(
      PdoDirection direction, u8 number) const noexcept {
    if (number >= kPdoCount) {
      return unexpected(PdoError::invalid_number);
    }
    const Slot& slot = slot_for(direction, number);
    if (!slot.configured) {
      return unexpected(PdoError::not_configured);
    }
    return slot.config;
  }

  void tick(u32 delta_ms) noexcept { now_ms_ += delta_ms; }
  [[nodiscard]] u32 now_ms() const noexcept { return now_ms_; }

  // A synchronous transmission is due on the n-th SYNC for a cyclic type
  // 1..240, on every SYNC for type 0 (the application event flag decides
  // whether there is anything new), and never for an event-driven type.
  [[nodiscard]] static constexpr bool sync_due(u8 transmission_type,
                                               u32 sync_counter) noexcept {
    if (transmission_type == 0u) {
      return true;
    }
    if (transmission_type > 240u) {
      return false;
    }
    if (sync_counter == 0u) {
      return false;
    }
    return (sync_counter % static_cast<u32>(transmission_type)) == 0u;
  }

  // TPDO transmit: operational only, gated by the inhibit time.
  [[nodiscard]] Expected<can::Frame, PdoError> transmit(
      u8 number, NmtState state) noexcept {
    if (number >= kPdoCount) {
      return unexpected(PdoError::invalid_number);
    }
    Slot& slot = tx_[static_cast<usize>(number)];
    if (!slot.configured) {
      return unexpected(PdoError::not_configured);
    }
    if (!slot.config.enabled) {
      return unexpected(PdoError::disabled);
    }
    if (state != NmtState::operational) {
      return unexpected(PdoError::not_operational);
    }
    if (slot.ever_sent && slot.config.inhibit_ms != 0u) {
      if (now_ms_ - slot.last_tx_ms <
          static_cast<u32>(slot.config.inhibit_ms)) {
        return unexpected(PdoError::inhibit_active);
      }
    }
    const auto frame = pack(number);
    if (!frame.has_value()) {
      return unexpected(frame.error());
    }
    slot.last_tx_ms = now_ms_;
    slot.ever_sent = true;
    return frame.value();
  }

  // RPDO receive: operational only; the COB-ID selects the PDO and the DLC
  // must match the mapped payload exactly.
  [[nodiscard]] Expected<void, PdoError> receive(const can::Frame& frame,
                                                 NmtState state) noexcept {
    if (state != NmtState::operational) {
      return unexpected(PdoError::not_operational);
    }
    if (frame.id.is_extended()) {
      return unexpected(PdoError::unknown_cob_id);
    }
    const u32 cob = frame.id.raw();
    Slot* match = nullptr;
    for (usize i = 0u; i < static_cast<usize>(kPdoCount); ++i) {
      if (rx_[i].configured &&
          static_cast<u32>(rx_[i].config.cob_id) == cob) {
        match = &rx_[i];
        break;
      }
    }
    if (match == nullptr) {
      return unexpected(PdoError::unknown_cob_id);
    }
    if (!match->config.enabled) {
      return unexpected(PdoError::disabled);
    }
    const u8 expected = static_cast<u8>(
        (static_cast<u32>(match->config.mapping.total_bits()) + 7u) / 8u);
    const u8 size = frame.size();
    if (size != expected) {
      return unexpected(PdoError::frame_length_mismatch);
    }
    u64 raw = 0u;
    for (u8 i = 0u; i < size; ++i) {
      raw |= static_cast<u64>(static_cast<u8>(frame.data[static_cast<usize>(i)]))
             << (8u * static_cast<u32>(i));
    }
    u32 shift = 0u;
    for (usize i = 0u; i < static_cast<usize>(match->config.mapping.count);
         ++i) {
      const PdoMappingEntry& entry = match->config.mapping.entries[i];
      const u64 value = (raw >> shift) & fitted_mask(entry.bit_length);
      const auto written = od_->write(entry.index, entry.sub_index, value);
      if (!written.has_value()) {
        // Configuration-time validation makes this unreachable for a valid
        // configuration; the mapping keeps the error path type-honest.
        if (written.error() == OdError::value_out_of_range) {
          return unexpected(PdoError::value_out_of_range);
        }
        return unexpected(PdoError::unknown_object);
      }
      shift += static_cast<u32>(entry.bit_length);
    }
    return Expected<void, PdoError>{};
  }

 private:
  struct Slot {
    PdoConfig config{};
    bool configured{false};
    u32 last_tx_ms{0u};
    bool ever_sent{false};
  };

  [[nodiscard]] constexpr Slot& slot_for(PdoDirection direction,
                                         u8 number) noexcept {
    return direction == PdoDirection::transmit
               ? tx_[static_cast<usize>(number)]
               : rx_[static_cast<usize>(number)];
  }

  [[nodiscard]] constexpr const Slot& slot_for(PdoDirection direction,
                                               u8 number) const noexcept {
    return direction == PdoDirection::transmit
               ? tx_[static_cast<usize>(number)]
               : rx_[static_cast<usize>(number)];
  }

  [[nodiscard]] Expected<can::Frame, PdoError> pack(u8 number) const noexcept {
    const PdoConfig& config = tx_[static_cast<usize>(number)].config;
    u64 raw = 0u;
    u32 shift = 0u;
    for (usize i = 0u; i < static_cast<usize>(config.mapping.count); ++i) {
      const PdoMappingEntry& entry = config.mapping.entries[i];
      const auto value = od_->read(entry.index, entry.sub_index);
      if (!value.has_value()) {
        return unexpected(PdoError::unknown_object);
      }
      raw |= (value.value() & fitted_mask(entry.bit_length)) << shift;
      shift += static_cast<u32>(entry.bit_length);
    }
    const u8 bytes = static_cast<u8>((shift + 7u) / 8u);
    can::Frame frame{};
    frame.id = can::Id::standard(config.cob_id);
    frame.dlc = static_cast<can::Dlc>(bytes);
    for (u8 i = 0u; i < bytes; ++i) {
      frame.data[static_cast<usize>(i)] = static_cast<std::byte>(
          static_cast<u8>((raw >> (8u * static_cast<u32>(i))) & 0xFFu));
    }
    return frame;
  }

  ObjectDictionary* od_;
  u8 node_id_{0};
  std::array<Slot, kPdoCount> tx_{};
  std::array<Slot, kPdoCount> rx_{};
  u32 now_ms_{0u};
};

// ===========================================================================
//  SDO server
// ===========================================================================

enum class SdoError : u8 {
  // The frame is not an 8-byte request addressed to this node's receive
  // COB-ID. Protocol-level failures are answered with an abort frame.
  wrong_cob_id,
};

struct SdoResponse {
  can::Frame frame{};
  bool send{false};  // false for a client abort: nothing is transmitted
};

// CiA 301 abort codes used by the server.
inline constexpr u32 kAbortToggle = 0x05030000u;
inline constexpr u32 kAbortCommand = 0x05040001u;
inline constexpr u32 kAbortReadWriteOnly = 0x06010001u;
inline constexpr u32 kAbortWriteReadOnly = 0x06010002u;
inline constexpr u32 kAbortNoObject = 0x06020000u;
inline constexpr u32 kAbortLengthHigh = 0x06070012u;
inline constexpr u32 kAbortLengthLow = 0x06070013u;
inline constexpr u32 kAbortValueRange = 0x06090030u;

class SdoServer {
 public:
  static constexpr u8 kMaxPayloadBytes = 8u;   // dictionary limit: 64 bits
  static constexpr u8 kSegmentDataBytes = 7u;  // classic CAN segment payload

  constexpr SdoServer(ObjectDictionary& od, u8 node_id) noexcept
      : od_{&od}, node_id_{node_id} {}

  [[nodiscard]] constexpr u8 node_id() const noexcept { return node_id_; }

  [[nodiscard]] static constexpr u16 rx_cob_id(u8 node_id) noexcept {
    return static_cast<u16>(0x600u + static_cast<u16>(node_id));
  }

  [[nodiscard]] static constexpr u16 tx_cob_id(u8 node_id) noexcept {
    return static_cast<u16>(0x580u + static_cast<u16>(node_id));
  }

  // Frames needed end to end for one client/server exchange: the initiate
  // request and response, plus a request and a response per 7-byte segment.
  [[nodiscard]] static constexpr usize frames_for(usize payload_bytes) noexcept {
    if (payload_bytes <= 4u) {
      return 2u;
    }
    return 2u + 2u * ((payload_bytes + 6u) / 7u);
  }

  [[nodiscard]] Expected<SdoResponse, SdoError> serve(
      const can::Frame& request) noexcept {
    if (request.id.is_extended() || request.rtr ||
        request.id.raw() != static_cast<u32>(rx_cob_id(node_id_)) ||
        request.size() != 8u) {
      return unexpected(SdoError::wrong_cob_id);
    }
    const u8 command = static_cast<u8>(request.bytes()[0]);
    const u8 ccs = static_cast<u8>(command >> 5u);
    const u16 index = little16(request.bytes(), 1u);
    const u8 sub = static_cast<u8>(request.bytes()[3]);
    switch (ccs) {
      case 2u: return serve_upload_initiate(index, sub);
      case 1u: return serve_download_initiate(command, index, sub, request);
      case 3u: return serve_upload_segment(command);
      case 0u: return serve_download_segment(command, request);
      case 4u: {
        // Client abort: abandon the transfer and stay silent.
        phase_ = Phase::idle;
        SdoResponse response{};
        return response;
      }
      default:
        return reply(abort_frame(index, sub, kAbortCommand));
    }
  }

 private:
  enum class Phase : u8 { idle, upload, download };

  [[nodiscard]] static constexpr u16 little16(const std::byte* bytes,
                                              usize offset) noexcept {
    const u16 lo = static_cast<u16>(static_cast<u8>(bytes[offset]));
    const u16 hi = static_cast<u16>(static_cast<u8>(bytes[offset + 1u]));
    return static_cast<u16>(lo | static_cast<u16>(hi << 8u));
  }

  [[nodiscard]] static constexpr u32 little32(const std::byte* bytes,
                                              usize offset) noexcept {
    u32 value = 0u;
    for (usize i = 0u; i < 4u; ++i) {
      value |= static_cast<u32>(static_cast<u8>(bytes[offset + i]))
               << (8u * static_cast<u32>(i));
    }
    return value;
  }

  static void put8(can::Frame& frame, usize offset, u8 value) noexcept {
    frame.data[offset] = static_cast<std::byte>(value);
  }

  static void put16(can::Frame& frame, usize offset, u16 value) noexcept {
    put8(frame, offset, static_cast<u8>(value & 0xFFu));
    put8(frame, offset + 1u, static_cast<u8>(value >> 8u));
  }

  static void put32(can::Frame& frame, usize offset, u32 value) noexcept {
    for (usize i = 0u; i < 4u; ++i) {
      put8(frame, offset + i,
           static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu));
    }
  }

  [[nodiscard]] static SdoResponse reply(can::Frame frame) noexcept {
    SdoResponse response{};
    response.frame = frame;
    response.send = true;
    return response;
  }

  [[nodiscard]] can::Frame abort_frame(u16 index, u8 sub_index,
                                       u32 code) const noexcept {
    can::Frame frame{};
    frame.id = can::Id::standard(tx_cob_id(node_id_));
    frame.dlc = can::Dlc::d8;
    put8(frame, 0u, 0x80u);
    put16(frame, 1u, index);
    put8(frame, 3u, sub_index);
    put32(frame, 4u, code);
    return frame;
  }

  [[nodiscard]] static constexpr u8 byte_length(u8 bit_length) noexcept {
    return static_cast<u8>((static_cast<u32>(bit_length) + 7u) / 8u);
  }

  [[nodiscard]] static u64 assemble(const std::byte* bytes, usize offset,
                                    u8 length) noexcept {
    u64 value = 0u;
    for (usize i = 0u; i < static_cast<usize>(length); ++i) {
      value |= static_cast<u64>(static_cast<u8>(bytes[offset + i]))
               << (8u * static_cast<u32>(i));
    }
    return value;
  }

  [[nodiscard]] Expected<SdoResponse, SdoError> serve_upload_initiate(
      u16 index, u8 sub) noexcept {
    const auto value = od_->read(index, sub);
    if (!value.has_value()) {
      if (value.error() == OdError::read_not_allowed) {
        return reply(abort_frame(index, sub, kAbortReadWriteOnly));
      }
      return reply(abort_frame(index, sub, kAbortNoObject));
    }
    const auto descriptor = od_->describe(index, sub);
    if (!descriptor.has_value()) {
      return reply(abort_frame(index, sub, kAbortNoObject));
    }
    const u8 bytes = byte_length(descriptor.value().bit_length);
    can::Frame frame{};
    frame.id = can::Id::standard(tx_cob_id(node_id_));
    frame.dlc = can::Dlc::d8;
    if (bytes <= 4u) {
      // Expedited upload: n = number of unused bytes, e = 1, s = 1.
      const u8 unused = static_cast<u8>(4u - bytes);
      put8(frame, 0u,
           static_cast<u8>(0x40u | static_cast<u8>(unused << 2u) | 0x03u));
      for (usize i = 0u; i < static_cast<usize>(bytes); ++i) {
        put8(frame, 4u + i,
             static_cast<u8>((value.value() >> (8u * static_cast<u32>(i))) &
                             0xFFu));
      }
      return reply(frame);
    }
    // Segmented upload: e = 0, s = 1, size = number of data bytes.
    upload_value_ = value.value();
    upload_bytes_ = bytes;
    upload_offset_ = 0u;
    upload_toggle_ = false;
    upload_index_ = index;
    upload_sub_ = sub;
    phase_ = Phase::upload;
    put8(frame, 0u, 0x41u);
    put16(frame, 1u, index);
    put8(frame, 3u, sub);
    put32(frame, 4u, static_cast<u32>(bytes));
    return reply(frame);
  }

  [[nodiscard]] Expected<SdoResponse, SdoError> serve_upload_segment(
      u8 command) noexcept {
    if (phase_ != Phase::upload) {
      return reply(abort_frame(0u, 0u, kAbortCommand));
    }
    const bool toggle = (command & 0x10u) != 0u;
    if (toggle != upload_toggle_) {
      return reply(abort_frame(upload_index_, upload_sub_, kAbortToggle));
    }
    const u8 remaining = static_cast<u8>(upload_bytes_ - upload_offset_);
    const u8 chunk = remaining < kSegmentDataBytes ? remaining
                                                   : kSegmentDataBytes;
    const u8 unused = static_cast<u8>(kSegmentDataBytes - chunk);
    const bool last = static_cast<u8>(upload_offset_ + chunk) >= upload_bytes_;
    can::Frame frame{};
    frame.id = can::Id::standard(tx_cob_id(node_id_));
    frame.dlc = can::Dlc::d8;
    put8(frame, 0u,
         static_cast<u8>(static_cast<u8>(toggle ? 0x10u : 0x00u) |
                         static_cast<u8>(unused << 1u) | (last ? 1u : 0u)));
    for (usize i = 0u; i < static_cast<usize>(chunk); ++i) {
      const u8 source = static_cast<u8>(upload_offset_ + static_cast<u8>(i));
      put8(frame, 1u + i,
           static_cast<u8>((upload_value_ >> (8u * static_cast<u32>(source))) &
                           0xFFu));
    }
    upload_offset_ = static_cast<u8>(upload_offset_ + chunk);
    upload_toggle_ = !upload_toggle_;
    if (last) {
      phase_ = Phase::idle;
    }
    return reply(frame);
  }

  [[nodiscard]] Expected<SdoResponse, SdoError> serve_download_initiate(
      u8 command, u16 index, u8 sub, const can::Frame& request) noexcept {
    const bool expedited = (command & 0x02u) != 0u;
    const bool sized = (command & 0x01u) != 0u;
    if (expedited) {
      if (!sized) {
        return reply(abort_frame(index, sub, kAbortCommand));
      }
      const u8 unused = static_cast<u8>((command >> 2u) & 0x03u);
      const u8 bytes = static_cast<u8>(4u - unused);
      const auto descriptor = od_->describe(index, sub);
      if (!descriptor.has_value()) {
        return reply(abort_frame(index, sub, kAbortNoObject));
      }
      if (!descriptor.value().writable()) {
        return reply(abort_frame(index, sub, kAbortWriteReadOnly));
      }
      const u8 object_bytes = byte_length(descriptor.value().bit_length);
      if (bytes > object_bytes) {
        return reply(abort_frame(index, sub, kAbortLengthHigh));
      }
      if (bytes < object_bytes) {
        return reply(abort_frame(index, sub, kAbortLengthLow));
      }
      const u64 value = assemble(request.bytes(), 4u, bytes);
      const auto written = od_->write(index, sub, value);
      if (!written.has_value()) {
        if (written.error() == OdError::value_out_of_range) {
          return reply(abort_frame(index, sub, kAbortValueRange));
        }
        return reply(abort_frame(index, sub, kAbortWriteReadOnly));
      }
      can::Frame frame{};
      frame.id = can::Id::standard(tx_cob_id(node_id_));
      frame.dlc = can::Dlc::d8;
      put8(frame, 0u, 0x60u);
      put16(frame, 1u, index);
      put8(frame, 3u, sub);
      return reply(frame);
    }
    if (!sized) {
      return reply(abort_frame(index, sub, kAbortCommand));
    }
    const u32 size = little32(request.bytes(), 4u);
    if (size <= 4u) {
      // A payload this small has an expedited form; segmented is a command
      // specifier error.
      return reply(abort_frame(index, sub, kAbortCommand));
    }
    if (size > static_cast<u32>(kMaxPayloadBytes)) {
      return reply(abort_frame(index, sub, kAbortLengthHigh));
    }
    const auto descriptor = od_->describe(index, sub);
    if (!descriptor.has_value()) {
      return reply(abort_frame(index, sub, kAbortNoObject));
    }
    if (!descriptor.value().writable()) {
      return reply(abort_frame(index, sub, kAbortWriteReadOnly));
    }
    const u8 object_bytes = byte_length(descriptor.value().bit_length);
    if (static_cast<u8>(size) > object_bytes) {
      return reply(abort_frame(index, sub, kAbortLengthHigh));
    }
    if (static_cast<u8>(size) < object_bytes) {
      return reply(abort_frame(index, sub, kAbortLengthLow));
    }
    download_index_ = index;
    download_sub_ = sub;
    download_expected_ = static_cast<u8>(size);
    download_received_ = 0u;
    download_toggle_ = false;
    download_buffer_.fill(0u);
    phase_ = Phase::download;
    can::Frame frame{};
    frame.id = can::Id::standard(tx_cob_id(node_id_));
    frame.dlc = can::Dlc::d8;
    put8(frame, 0u, 0x60u);
    put16(frame, 1u, index);
    put8(frame, 3u, sub);
    return reply(frame);
  }

  [[nodiscard]] Expected<SdoResponse, SdoError> serve_download_segment(
      u8 command, const can::Frame& request) noexcept {
    if (phase_ != Phase::download) {
      return reply(abort_frame(0u, 0u, kAbortCommand));
    }
    const bool toggle = (command & 0x10u) != 0u;
    if (toggle != download_toggle_) {
      return reply(abort_frame(download_index_, download_sub_, kAbortToggle));
    }
    const bool last = (command & 0x01u) != 0u;
    const u8 declared_unused = static_cast<u8>((command >> 1u) & 0x07u);
    if (!last && declared_unused != 0u) {
      return reply(abort_frame(download_index_, download_sub_, kAbortCommand));
    }
    const u8 unused = last ? declared_unused : 0u;
    const u8 chunk = static_cast<u8>(kSegmentDataBytes - unused);
    const u8 new_total = static_cast<u8>(download_received_ + chunk);
    if (new_total > download_expected_) {
      return reply(abort_frame(download_index_, download_sub_,
                               kAbortLengthHigh));
    }
    for (usize i = 0u; i < static_cast<usize>(chunk); ++i) {
      download_buffer_[static_cast<usize>(download_received_ +
                                          static_cast<u8>(i))] =
          static_cast<u8>(request.bytes()[1u + i]);
    }
    if (last) {
      if (new_total != download_expected_) {
        return reply(abort_frame(download_index_, download_sub_,
                                 kAbortLengthLow));
      }
      u64 value = 0u;
      for (usize i = 0u; i < static_cast<usize>(download_expected_); ++i) {
        value |= static_cast<u64>(download_buffer_[i])
                 << (8u * static_cast<u32>(i));
      }
      const auto written = od_->write(download_index_, download_sub_, value);
      if (!written.has_value()) {
        if (written.error() == OdError::value_out_of_range) {
          return reply(abort_frame(download_index_, download_sub_,
                                   kAbortValueRange));
        }
        return reply(abort_frame(download_index_, download_sub_,
                                 kAbortWriteReadOnly));
      }
      phase_ = Phase::idle;
    } else {
      download_received_ = new_total;
    }
    download_toggle_ = !download_toggle_;
    can::Frame frame{};
    frame.id = can::Id::standard(tx_cob_id(node_id_));
    frame.dlc = can::Dlc::d8;
    put8(frame, 0u,
         static_cast<u8>(0x20u | static_cast<u8>(toggle ? 0x10u : 0x00u)));
    return reply(frame);
  }

  ObjectDictionary* od_;
  u8 node_id_{0};
  Phase phase_{Phase::idle};
  u64 upload_value_{0};
  u8 upload_bytes_{0};
  u8 upload_offset_{0};
  bool upload_toggle_{false};
  u16 upload_index_{0};
  u8 upload_sub_{0};
  u8 download_expected_{0};
  u8 download_received_{0};
  bool download_toggle_{false};
  u16 download_index_{0};
  u8 download_sub_{0};
  std::array<u8, kMaxPayloadBytes> download_buffer_{};
};

}  // namespace embedded::proto::canopen

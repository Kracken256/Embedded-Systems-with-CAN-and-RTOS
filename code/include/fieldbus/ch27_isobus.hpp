#pragma once
// ---------------------------------------------------------------------------
//  ISO 11783 (ISOBUS) — identifier vocabulary, Virtual Terminal object-pool
//  upload, Task Controller DDOP process data, and the Extended Transport
//  Protocol.
//
//  The network is J1939 at 250 kbit/s with an agricultural vocabulary. Three
//  mechanisms decide whether an implement works on a given tractor:
//
//    1. the 29-bit identifier and the function-specific source address;
//    2. the Virtual Terminal upload, which is complete only when the pool
//       passes end-of-pool validation under stable 16-bit object IDs;
//    3. the Task Controller DDOP, which gives every process-data element one
//       documented meaning and one owning source.
//
//  ETP is the transport for object pools and DDOP files too large for the
//  seven-packet J1939 transport. A data frame carries one sequence byte and
//  seven payload bytes; the packet number is 24 bits and the total length is
//  32 bits, so the largest message is (2^24 - 1) * 7 = 117,440,505 bytes.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic allocation, no
//  exception, no RTTI, no virtual dispatch, no global mutable state. All
//  storage is fixed capacity and every fallible operation returns
//  embedded::Expected. Namespaces and reserved names are locked in SPEC.md
//  sections 16 and 17.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "fieldbus/fieldbus_types.hpp"

namespace embedded::proto::fieldbus {

// ---------------------------------------------------------------------------
//  J1939 / ISO 11783 identifier.
//
//  bits 28..26  priority (0..7, 0 is highest)
//  bit  25      extended data page (EDP)
//  bit  24      data page (DP)
//  bits 23..16  PDU format (PF)
//  bits 15..8   PDU specific (PS: destination for PDU1, group extension PDU2)
//  bits 7..0    source address (SA)
//
//  PF < 240 is PDU1 and PS is a destination address, so it is not part of the
//  PGN. PF >= 240 is PDU2 and PS is the low byte of the PGN.
// ---------------------------------------------------------------------------

inline constexpr u32 kIsobusMaxIdentifier = 0x1FFF'FFFFU;
inline constexpr u32 kIsobusMaxPgn = 0x0003'FFFFU;
inline constexpr u8 kIsobusMaxPriority = 7U;
inline constexpr u8 kIsobusFunctionAddressMax = 0x7FU;
inline constexpr u8 kIsobusNullAddress = 0xFEU;
inline constexpr u8 kIsobusGlobalAddress = 0xFFU;
inline constexpr u8 kIsobusMaxAddress = 0xFDU;
inline constexpr u8 kIsobusPdu1Limit = 240U;

struct IsobusIdentifier {
  u8 priority{0U};
  u8 edp{0U};
  u8 dp{0U};
  u8 pf{0U};
  u8 ps{0U};
  u8 sa{0U};

  [[nodiscard]] constexpr bool pdu1() const noexcept {
    return pf < kIsobusPdu1Limit;
  }

  // For PDU1 the PS byte is the destination; for PDU2 the message is global.
  [[nodiscard]] constexpr u8 destination() const noexcept {
    return pdu1() ? ps : kIsobusGlobalAddress;
  }

  // The PGN excludes PS for PDU1 and includes it for PDU2.
  [[nodiscard]] constexpr u32 pgn() const noexcept {
    return (static_cast<u32>(edp) << 17U) |
           (static_cast<u32>(dp) << 16U) |
           (static_cast<u32>(pf) << 8U) |
           (pdu1() ? 0U : static_cast<u32>(ps));
  }

  [[nodiscard]] constexpr u32 encode() const noexcept {
    return (static_cast<u32>(priority & 0x07U) << 26U) |
           (static_cast<u32>(edp & 0x01U) << 25U) |
           (static_cast<u32>(dp & 0x01U) << 24U) |
           (static_cast<u32>(pf) << 16U) |
           (static_cast<u32>(ps) << 8U) |
           static_cast<u32>(sa);
  }

  // A decoded identifier is always well formed: the 29-bit mask removes the
  // two CAN IDE bits, and every remaining field is a byte or a 3-bit value.
  [[nodiscard]] static constexpr Expected<IsobusIdentifier, FieldbusError>
  decode(u32 identifier) noexcept {
    if (identifier > kIsobusMaxIdentifier) {
      return unexpected(FieldbusError::bad_pgn);
    }
    IsobusIdentifier out{};
    out.priority = static_cast<u8>((identifier >> 26U) & 0x07U);
    out.edp = static_cast<u8>((identifier >> 25U) & 0x01U);
    out.dp = static_cast<u8>((identifier >> 24U) & 0x01U);
    out.pf = static_cast<u8>((identifier >> 16U) & 0xFFU);
    out.ps = static_cast<u8>((identifier >> 8U) & 0xFFU);
    out.sa = static_cast<u8>(identifier & 0xFFU);
    return out;
  }

  // Compose an identifier from the semantic fields. A PDU1 PGN must carry a
  // zero group extension, because PS is supplied separately as destination.
  [[nodiscard]] static constexpr Expected<IsobusIdentifier, FieldbusError>
  make(u8 priority, u32 pgn, u8 destination_address, u8 source_address) noexcept {
    if (priority > kIsobusMaxPriority || pgn > kIsobusMaxPgn) {
      return unexpected(FieldbusError::bad_pgn);
    }
    const u8 pf = static_cast<u8>((pgn >> 8U) & 0xFFU);
    u8 ps = static_cast<u8>(pgn & 0xFFU);
    if (pf < kIsobusPdu1Limit) {
      if (ps != 0U) {
        return unexpected(FieldbusError::bad_pgn);
      }
      ps = destination_address;
    }
    IsobusIdentifier out{};
    out.priority = priority;
    out.edp = static_cast<u8>((pgn >> 17U) & 0x01U);
    out.dp = static_cast<u8>((pgn >> 16U) & 0x01U);
    out.pf = pf;
    out.ps = ps;
    out.sa = source_address;
    return out;
  }
};

// ---------------------------------------------------------------------------
//  Virtual Terminal object-pool upload.
//
//  The upload is an explicit state machine. A client that infers the phase
//  from counters accepts a Get Memory response as if it were an End of Pool
//  response; a client with stored state cannot. Object IDs are data, not an
//  allocation order: load_pool keeps the IDs from the immutable pool image
//  and sorts the table by ID, so the same image produces the same upload
//  sequence after every power cycle.
// ---------------------------------------------------------------------------

inline constexpr u8 kIsobusVtVersion = 4U;
inline constexpr usize kIsobusVtMaxObjects = 32U;
inline constexpr u32 kIsobusVtMaxPoolBytes = 1'048'576U;
inline constexpr u16 kIsobusVtNullObjectId = 0xFFFFU;

// Object type values are the ISO 11783-6 assignments. Only the types used by
// the upload machine are named; the type byte is carried unchanged.
enum class VtObjectType : u8 {
  working_set = 0U,
  data_mask = 1U,
  alarm_mask = 2U,
  container = 3U,
  soft_key_mask = 4U,
  key = 5U,
  button = 6U,
  input_number = 7U,
  input_string = 8U,
  input_list = 9U,
  output_number = 10U,
  output_string = 11U,
  output_list = 12U,
  graphics = 13U,
  scaled_graphic = 14U,
  number_variable = 15U,
  string_variable = 16U,
  font_attribute = 17U,
  line_attribute = 18U,
  fill_attribute = 19U,
  input_attributes = 20U,
  object_pointer = 21U,
  macro = 22U,
  colour_map = 23U,
  window_mask = 24U,
  key_group = 25U,
  graphics_context = 26U,
  object_label = 27U
};

struct VtObject {
  u16 id{0U};
  VtObjectType type{VtObjectType::working_set};
  u32 size{0U};
};

enum class VtUploadState : u8 {
  idle = 0,
  status_sent,
  memory_granted,
  count_granted,
  address_granted,
  transferring,
  complete,
  fault
};

// The request names follow the trace vocabulary used by ISOBUS tools. Only
// Get Memory (0xC0), Object Pool Transfer (0x11), and End of Object Pool
// (0x12) are wire functions in ISO 11783-6; the object-count and pool-address
// phases are the client's checks on the memory grant, not separate PGNs.
enum class VtRequestKind : u8 {
  get_memory = 0,
  get_number_of_objects,
  object_pool_address,
  object_pool_transfer,
  end_of_pool
};

enum class VtResponseKind : u8 {
  status = 0,
  get_memory,
  get_number_of_objects,
  object_pool_address,
  object_pool_transfer,
  end_of_pool
};

struct VtRequest {
  VtRequestKind kind{VtRequestKind::get_memory};
  u32 value{0U};
  u32 size{0U};
  u16 object_id{0U};
  u8 version{0U};  // VT version reported in the Get Memory response
};

struct VtResponse {
  VtResponseKind kind{VtResponseKind::status};
  u32 value{0U};
  u32 size{0U};
  u16 object_id{0U};
  u8 version{0U};
};

class IsobusVtClient {
 public:
  static constexpr usize kMaxObjects = kIsobusVtMaxObjects;
  static constexpr u32 kMaxPoolBytes = kIsobusVtMaxPoolBytes;
  static constexpr u8 kClientVersion = kIsobusVtVersion;

  constexpr IsobusVtClient() noexcept = default;

  // Load an immutable pool image. The image owns the IDs; this function never
  // allocates one. The table is sorted by ID so a different enumeration order
  // in the source file cannot change the upload order.
  [[nodiscard]] constexpr Expected<void, FieldbusError> load_pool(
      std::span<const VtObject> objects) noexcept {
    if (objects.empty() || objects.size() > kMaxObjects) {
      return unexpected(FieldbusError::bad_length);
    }

    u32 total = 0U;
    for (usize index = 0U; index < objects.size(); ++index) {
      const VtObject& object = objects[index];
      if (object.id == kIsobusVtNullObjectId || object.size < 3U) {
        return unexpected(FieldbusError::object_id_collision);
      }
      if (object.size > kMaxPoolBytes - total) {
        return unexpected(FieldbusError::pool_overflow);
      }
      total += object.size;
      for (usize earlier = 0U; earlier < index; ++earlier) {
        if (objects[earlier].id == object.id) {
          return unexpected(FieldbusError::object_id_collision);
        }
      }
    }

    for (usize index = 0U; index < objects.size(); ++index) {
      objects_[index] = objects[index];
    }
    count_ = objects.size();

    // Insertion sort: at most 32 entries, so the worst case is 496 moves and
    // the table is still in ID order when the upload begins.
    for (usize index = 1U; index < count_; ++index) {
      const VtObject key = objects_[index];
      usize position = index;
      while (position > 0U && objects_[position - 1U].id > key.id) {
        objects_[position] = objects_[position - 1U];
        --position;
      }
      objects_[position] = key;
    }

    pool_bytes_ = total;
    address_ = 0U;
    window_ = 0U;
    transfer_index_ = 0U;
    transfer_bytes_ = 0U;
    version_ = 0U;
    state_ = VtUploadState::idle;
    return {};
  }

  // A source address is an 8-bit control-function address. The range 0x00..0x7F
  // is function-specific; 0x80..0xFD is claimed dynamically. 0xFE is null and
  // 0xFF is global, so neither can identify a source.
  [[nodiscard]] constexpr Expected<void, FieldbusError> claim_address(
      u8 address) noexcept {
    if (address > kIsobusMaxAddress) {
      return unexpected(FieldbusError::address_claim);
    }
    source_address_ = address;
    return {};
  }

  // VT_STATUS starts the exchange and identifies the active VT. The version is
  // not in that message; it arrives in the Get Memory response, so it is
  // supplied with that request and negotiated down to the client's version.
  // Version zero is the 2001 limited-feature set, outside this client profile.
  [[nodiscard]] constexpr Expected<VtResponse, FieldbusError> begin_upload()
      noexcept {
    if (state_ != VtUploadState::idle) {
      return unexpected(FieldbusError::upload_state);
    }
    if (count_ == 0U) {
      return unexpected(FieldbusError::upload_state);
    }
    if (source_address_ == kIsobusNullAddress) {
      return unexpected(FieldbusError::address_claim);
    }

    state_ = VtUploadState::status_sent;

    VtResponse response{};
    response.kind = VtResponseKind::status;
    return response;
  }

  // One request advances at most one phase. A request in the wrong phase is
  // refused and leaves the state untouched, so the caller can retry after a
  // timeout without corrupting the upload.
  [[nodiscard]] constexpr Expected<VtResponse, FieldbusError> step(
      const VtRequest& request) noexcept {
    VtResponse response{};

    switch (request.kind) {
      case VtRequestKind::get_memory: {
        if (state_ != VtUploadState::status_sent) {
          return unexpected(FieldbusError::upload_state);
        }
        if (request.version == 0U) {
          return unexpected(FieldbusError::bad_length);
        }
        if (request.value < pool_bytes_) {
          return unexpected(FieldbusError::pool_overflow);
        }
        version_ = (request.version < kClientVersion) ? request.version
                                                      : kClientVersion;
        window_ = request.value;
        state_ = VtUploadState::memory_granted;
        response.kind = VtResponseKind::get_memory;
        response.value = pool_bytes_;
        response.version = version_;
        return response;
      }

      case VtRequestKind::get_number_of_objects: {
        if (state_ != VtUploadState::memory_granted) {
          return unexpected(FieldbusError::upload_state);
        }
        if (request.value < static_cast<u32>(count_)) {
          return unexpected(FieldbusError::pool_overflow);
        }
        state_ = VtUploadState::count_granted;
        response.kind = VtResponseKind::get_number_of_objects;
        response.value = static_cast<u32>(count_);
        return response;
      }

      case VtRequestKind::object_pool_address: {
        if (state_ != VtUploadState::count_granted) {
          return unexpected(FieldbusError::upload_state);
        }
        if (request.size < pool_bytes_) {
          return unexpected(FieldbusError::pool_overflow);
        }
        if (request.value > 0xFFFF'FFFFU - request.size) {
          return unexpected(FieldbusError::bad_length);
        }
        address_ = request.value;
        window_ = request.size;
        state_ = VtUploadState::address_granted;
        response.kind = VtResponseKind::object_pool_address;
        response.value = address_;
        response.size = window_;
        return response;
      }

      case VtRequestKind::object_pool_transfer: {
        if (state_ != VtUploadState::address_granted &&
            state_ != VtUploadState::transferring) {
          return unexpected(FieldbusError::upload_state);
        }
        if (transfer_index_ >= count_) {
          return unexpected(FieldbusError::upload_state);
        }
        const VtObject& object = objects_[transfer_index_];
        if (request.object_id != object.id) {
          return unexpected(FieldbusError::object_id_collision);
        }
        if (object.size > window_ - transfer_bytes_) {
          return unexpected(FieldbusError::pool_overflow);
        }
        transfer_bytes_ += object.size;
        transfer_index_ += 1U;
        state_ = VtUploadState::transferring;
        response.kind = VtResponseKind::object_pool_transfer;
        response.value = object.size;
        response.size = static_cast<u32>(object.type);
        response.object_id = object.id;
        return response;
      }

      case VtRequestKind::end_of_pool: {
        if (state_ != VtUploadState::transferring ||
            transfer_index_ != count_) {
          return unexpected(FieldbusError::upload_state);
        }
        const Expected<void, FieldbusError> valid = validate_pool();
        if (!valid.has_value()) {
          state_ = VtUploadState::fault;
          return unexpected(valid.error());
        }
        state_ = VtUploadState::complete;
        response.kind = VtResponseKind::end_of_pool;
        response.value = checksum();
        response.size = pool_bytes_;
        return response;
      }

      default:
        return unexpected(FieldbusError::upload_state);
    }
  }

  [[nodiscard]] constexpr usize object_count() const noexcept {
    return count_;
  }

  [[nodiscard]] constexpr u32 required_bytes() const noexcept {
    return pool_bytes_;
  }

  [[nodiscard]] constexpr VtUploadState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr u8 negotiated_version() const noexcept {
    return version_;
  }

  [[nodiscard]] constexpr u8 source_address() const noexcept {
    return source_address_;
  }

  [[nodiscard]] constexpr Expected<VtObject, FieldbusError> object(
      usize index) const noexcept {
    if (index >= count_) {
      return unexpected(FieldbusError::bad_length);
    }
    return objects_[index];
  }

  // A stable fingerprint of the pool image. The test compares the fingerprint
  // of two independently loaded clients, and the End of Pool response must
  // carry the same value.
  [[nodiscard]] constexpr u32 checksum() const noexcept {
    u32 sum = 0x811C'9DC5U;
    for (usize index = 0U; index < count_; ++index) {
      sum ^= static_cast<u32>(objects_[index].id);
      sum *= 16'777'619U;
      sum ^= static_cast<u32>(objects_[index].type);
      sum *= 16'777'619U;
      sum ^= objects_[index].size;
      sum *= 16'777'619U;
    }
    return sum;
  }

 private:
  [[nodiscard]] constexpr Expected<void, FieldbusError> validate_pool()
      const noexcept {
    if (count_ == 0U || count_ > kMaxObjects) {
      return unexpected(FieldbusError::bad_length);
    }
    if (pool_bytes_ > kMaxPoolBytes) {
      return unexpected(FieldbusError::pool_overflow);
    }
    for (usize index = 0U; index < count_; ++index) {
      if (objects_[index].id == kIsobusVtNullObjectId ||
          objects_[index].size < 3U) {
        return unexpected(FieldbusError::object_id_collision);
      }
      if (index > 0U &&
          objects_[index - 1U].id >= objects_[index].id) {
        return unexpected(FieldbusError::object_id_collision);
      }
    }
    return {};
  }

  std::array<VtObject, kMaxObjects> objects_{};
  usize count_{0U};
  u32 pool_bytes_{0U};
  u32 address_{0U};
  u32 window_{0U};
  u32 transfer_bytes_{0U};
  usize transfer_index_{0U};
  u8 version_{0U};
  u8 source_address_{kIsobusNullAddress};
  VtUploadState state_{VtUploadState::idle};
};

// ---------------------------------------------------------------------------
//  Task Controller DDOP and process data.
//
//  A DDOP element carries a DDI, a value presentation (scale and offset), and
//  the four process-data quantities the Task Controller exchanges: setpoint,
//  actual, default, and step. Physical values are held in thousandths of an
//  engineering unit, so the codec stays integer-only.
// ---------------------------------------------------------------------------

inline constexpr usize kTcMaxElements = 16U;
inline constexpr usize kTcMaxAssignments = 16U;
inline constexpr i64 kTcMinValue = -2'147'483'648;
inline constexpr i64 kTcMaxValue = 2'147'483'647;

struct TcElement {
  u16 id{0U};
  u16 ddi{0U};
  i32 scale{0};   // thousandths of an engineering unit per raw count
  i32 offset{0};  // thousandths of an engineering unit at raw zero
  i32 setpoint{0};
  i32 actual{0};
  i32 default_value{0};
  i32 step{0};
};

enum class TcQuantity : u8 {
  setpoint = 0,
  actual,
  default_value,
  step
};

struct TcAssignment {
  u16 element_id{0U};
  u8 source{0U};
};

class TaskController {
 public:
  static constexpr usize kMaxElements = kTcMaxElements;
  static constexpr usize kMaxAssignments = kTcMaxAssignments;

  constexpr TaskController() noexcept = default;

  [[nodiscard]] constexpr Expected<void, FieldbusError> load_ddop(
      std::span<const TcElement> elements) noexcept {
    if (elements.empty() || elements.size() > kMaxElements) {
      return unexpected(FieldbusError::bad_length);
    }
    for (usize index = 0U; index < elements.size(); ++index) {
      const TcElement& element = elements[index];
      if (element.id == 0xFFFFU || element.scale == 0) {
        return unexpected(FieldbusError::ddop_conflict);
      }
      for (usize earlier = 0U; earlier < index; ++earlier) {
        if (elements[earlier].id == element.id) {
          return unexpected(FieldbusError::ddop_conflict);
        }
      }
    }
    for (usize index = 0U; index < elements.size(); ++index) {
      elements_[index] = elements[index];
    }
    count_ = elements.size();
    assignment_count_ = 0U;
    return {};
  }

  [[nodiscard]] constexpr Expected<i32, FieldbusError> set_value(
      u16 element_id, TcQuantity quantity, i32 raw) noexcept {
    const Expected<usize, FieldbusError> index = index_of(element_id);
    if (!index.has_value()) {
      return unexpected(index.error());
    }
    store(elements_[index.value()], quantity, raw);
    return raw;
  }

  // Physical value in thousandths of an engineering unit.
  [[nodiscard]] constexpr Expected<i32, FieldbusError> encode(
      u16 element_id, TcQuantity quantity) const noexcept {
    const Expected<usize, FieldbusError> index = index_of(element_id);
    if (!index.has_value()) {
      return unexpected(index.error());
    }
    const TcElement& element = elements_[index.value()];
    const i64 physical =
        static_cast<i64>(load(element, quantity)) *
            static_cast<i64>(element.scale) +
        static_cast<i64>(element.offset);
    if (physical < kTcMinValue || physical > kTcMaxValue) {
      return unexpected(FieldbusError::bad_length);
    }
    return static_cast<i32>(physical);
  }

  // Inverse of encode. Integer division truncates toward zero; a DDI whose
  // presentation requires rounding must round before calling decode.
  [[nodiscard]] constexpr Expected<i32, FieldbusError> decode(
      u16 element_id, TcQuantity quantity, i32 physical_milli) noexcept {
    const Expected<usize, FieldbusError> index = index_of(element_id);
    if (!index.has_value()) {
      return unexpected(index.error());
    }
    TcElement& element = elements_[index.value()];
    const i64 numerator = static_cast<i64>(physical_milli) -
                          static_cast<i64>(element.offset);
    const i64 raw = numerator / static_cast<i64>(element.scale);
    if (raw < kTcMinValue || raw > kTcMaxValue) {
      return unexpected(FieldbusError::bad_length);
    }
    const i32 value = static_cast<i32>(raw);
    store(element, quantity, value);
    return value;
  }

  // One process-data element has one owner. Re-assigning it to the same source
  // is idempotent; assigning it to a second source is a DDOP conflict.
  [[nodiscard]] constexpr Expected<void, FieldbusError> assign(
      u16 element_id, u8 source_address) noexcept {
    const Expected<usize, FieldbusError> index = index_of(element_id);
    if (!index.has_value()) {
      return unexpected(FieldbusError::ddop_conflict);
    }
    if (source_address >= kIsobusNullAddress) {
      return unexpected(FieldbusError::address_claim);
    }
    for (usize slot = 0U; slot < assignment_count_; ++slot) {
      if (assignments_[slot].element_id == element_id) {
        if (assignments_[slot].source == source_address) {
          return {};
        }
        return unexpected(FieldbusError::ddop_conflict);
      }
    }
    if (assignment_count_ >= kMaxAssignments) {
      return unexpected(FieldbusError::ddop_conflict);
    }
    assignments_[assignment_count_] = TcAssignment{element_id, source_address};
    assignment_count_ += 1U;
    return {};
  }

  [[nodiscard]] constexpr Expected<u8, FieldbusError> assigned_source(
      u16 element_id) const noexcept {
    for (usize slot = 0U; slot < assignment_count_; ++slot) {
      if (assignments_[slot].element_id == element_id) {
        return assignments_[slot].source;
      }
    }
    return unexpected(FieldbusError::ddop_conflict);
  }

  [[nodiscard]] constexpr usize element_count() const noexcept {
    return count_;
  }

  [[nodiscard]] constexpr Expected<TcElement, FieldbusError> element(
      usize index) const noexcept {
    if (index >= count_) {
      return unexpected(FieldbusError::ddop_conflict);
    }
    return elements_[index];
  }

 private:
  [[nodiscard]] constexpr Expected<usize, FieldbusError> index_of(
      u16 element_id) const noexcept {
    for (usize index = 0U; index < count_; ++index) {
      if (elements_[index].id == element_id) {
        return index;
      }
    }
    return unexpected(FieldbusError::ddop_conflict);
  }

  [[nodiscard]] static constexpr i32 load(const TcElement& element,
                                         TcQuantity quantity) noexcept {
    switch (quantity) {
      case TcQuantity::setpoint:
        return element.setpoint;
      case TcQuantity::actual:
        return element.actual;
      case TcQuantity::default_value:
        return element.default_value;
      case TcQuantity::step:
        return element.step;
      default:
        return element.setpoint;
    }
  }

  static constexpr void store(TcElement& element, TcQuantity quantity,
                              i32 value) noexcept {
    switch (quantity) {
      case TcQuantity::setpoint:
        element.setpoint = value;
        break;
      case TcQuantity::actual:
        element.actual = value;
        break;
      case TcQuantity::default_value:
        element.default_value = value;
        break;
      case TcQuantity::step:
        element.step = value;
        break;
      default:
        break;
    }
  }

  std::array<TcElement, kMaxElements> elements_{};
  std::array<TcAssignment, kMaxAssignments> assignments_{};
  usize count_{0U};
  usize assignment_count_{0U};
};

// ---------------------------------------------------------------------------
//  Extended Transport Protocol receiver.
//
//  ETP.CM (0xC800) negotiates: RTS carries the 32-bit message length,
//  CTS carries an 8-bit packet count and a 24-bit next packet number, DPO
//  carries a 24-bit offset, and EOMA acknowledges the total. ETP.DT (0xC700)
//  carries one 8-bit sequence number and seven payload bytes. The sequence
//  restarts at one for each window; the packet number is absolute.
// ---------------------------------------------------------------------------

inline constexpr usize kEtpBytesPerPacket = 7U;
inline constexpr u32 kEtpMaxPacketNumber = 0x00FF'FFFFU;
inline constexpr u32 kEtpMaxPayload =
    kEtpMaxPacketNumber * static_cast<u32>(kEtpBytesPerPacket);
inline constexpr u32 kEtpMinPayload = 1'786U;
inline constexpr usize kEtpReassemblyCapacity = 65'536U;
inline constexpr u8 kEtpMaxWindow = 255U;

static_assert(kEtpMaxPayload == 117'440'505U,
              "ETP maximum is (2^24 - 1) packets of seven bytes");

enum class EtpState : u8 {
  idle = 0,
  awaiting_window,
  receiving,
  complete,
  fault
};

struct EtpWindow {
  u8 packets{0U};
  u32 next_packet{0U};
};

class EtpSession {
 public:
  static constexpr u32 kMaxPayload = kEtpMaxPayload;
  static constexpr u32 kMinPayload = kEtpMinPayload;
  static constexpr usize kCapacity = kEtpReassemblyCapacity;

  constexpr EtpSession() noexcept = default;

  // ETP is destination-specific: a PDU2 PGN has no destination and cannot be
  // carried. The total must fit both the protocol and the local buffer.
  [[nodiscard]] constexpr Expected<void, FieldbusError> open(
      u32 pgn, u32 total_bytes) noexcept {
    if (state_ != EtpState::idle) {
      return unexpected(FieldbusError::etp_window);
    }
    if (total_bytes < kEtpMinPayload || total_bytes > kEtpMaxPayload ||
        total_bytes > static_cast<u32>(kEtpReassemblyCapacity)) {
      return unexpected(FieldbusError::bad_length);
    }
    if (pgn > kIsobusMaxPgn) {
      return unexpected(FieldbusError::bad_pgn);
    }
    const u8 pf = static_cast<u8>((pgn >> 8U) & 0xFFU);
    if (pf >= kIsobusPdu1Limit) {
      return unexpected(FieldbusError::bad_pgn);
    }

    pgn_ = pgn;
    total_bytes_ = total_bytes;
    total_packets_ = total_bytes / static_cast<u32>(kEtpBytesPerPacket);
    if ((total_bytes % static_cast<u32>(kEtpBytesPerPacket)) != 0U) {
      total_packets_ += 1U;
    }
    next_packet_ = 0U;
    received_bytes_ = 0U;
    packets_in_window_ = 0U;
    window_packets_ = 0U;
    state_ = EtpState::awaiting_window;
    return {};
  }

  // Grant a window. The receiver never grants more packets than remain, and
  // the sender's sequence numbers restart at one for this window.
  [[nodiscard]] constexpr Expected<EtpWindow, FieldbusError> issue_cts(
      u8 requested_packets) noexcept {
    if (state_ != EtpState::awaiting_window || requested_packets == 0U) {
      return unexpected(FieldbusError::etp_window);
    }
    const u32 remaining = total_packets_ - next_packet_;
    u32 count = static_cast<u32>(requested_packets);
    if (count > remaining) {
      count = remaining;
    }
    if (count == 0U || count > static_cast<u32>(kEtpMaxWindow)) {
      return unexpected(FieldbusError::etp_window);
    }

    granted_packets_ = static_cast<u8>(count);
    window_packets_ = static_cast<u8>(count);
    packets_in_window_ = 0U;
    state_ = EtpState::receiving;

    EtpWindow window{};
    window.packets = static_cast<u8>(count);
    window.next_packet = next_packet_ + 1U;
    return window;
  }

  // The sender answers a CTS with a Data Packet Offset (DPO) before the first
  // data frame. A DPO may narrow the window but never widen it, and its packet
  // number must be exactly the one the CTS granted. A missing DPO leaves the
  // full grant outstanding.
  [[nodiscard]] constexpr Expected<void, FieldbusError> apply_dpo(
      u8 packets, u32 packet_offset) noexcept {
    if (state_ != EtpState::receiving || packets_in_window_ != 0U) {
      return unexpected(FieldbusError::etp_window);
    }
    if (packet_offset != next_packet_ + 1U) {
      return unexpected(FieldbusError::etp_window);
    }
    if (packets == 0U || packets > granted_packets_) {
      return unexpected(FieldbusError::etp_window);
    }
    window_packets_ = packets;
    return {};
  }

  // Consume one data frame. The expected sequence is relative to the window;
  // the expected byte offset is relative to the whole message.
  [[nodiscard]] constexpr Expected<void, FieldbusError> accept_packet(
      u8 sequence, std::span<const u8> payload) noexcept {
    if (state_ != EtpState::receiving) {
      return unexpected(FieldbusError::etp_window);
    }
    if (packets_in_window_ >= window_packets_) {
      return unexpected(FieldbusError::etp_window);
    }
    const u8 expected = static_cast<u8>(packets_in_window_ + 1U);
    if (sequence != expected) {
      state_ = EtpState::fault;
      return unexpected(FieldbusError::etp_sequence);
    }

    const u32 offset = next_packet_ * static_cast<u32>(kEtpBytesPerPacket);
    const u32 remaining = total_bytes_ - offset;
    const usize required =
        (remaining < static_cast<u32>(kEtpBytesPerPacket))
            ? static_cast<usize>(remaining)
            : kEtpBytesPerPacket;
    if (payload.size() != required) {
      return unexpected(FieldbusError::bad_length);
    }

    const usize base = static_cast<usize>(offset);
    for (usize index = 0U; index < required; ++index) {
      buffer_[base + index] = payload[index];
    }
    next_packet_ += 1U;
    packets_in_window_ = static_cast<u8>(packets_in_window_ + 1U);
    received_bytes_ += static_cast<u32>(required);

    if (next_packet_ == total_packets_) {
      state_ = EtpState::complete;
    } else if (packets_in_window_ == window_packets_) {
      state_ = EtpState::awaiting_window;
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, FieldbusError> finish()
      const noexcept {
    if (state_ != EtpState::complete) {
      return unexpected(FieldbusError::etp_window);
    }
    return static_cast<usize>(total_bytes_);
  }

  [[nodiscard]] constexpr EtpState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr u32 pgn() const noexcept {
    return pgn_;
  }

  [[nodiscard]] constexpr u32 total_bytes() const noexcept {
    return total_bytes_;
  }

  [[nodiscard]] constexpr u32 total_packets() const noexcept {
    return total_packets_;
  }

  [[nodiscard]] constexpr u32 next_packet() const noexcept {
    return next_packet_ + 1U;
  }

  [[nodiscard]] constexpr u32 received_bytes() const noexcept {
    return received_bytes_;
  }

  [[nodiscard]] constexpr std::span<const u8> data() const noexcept {
    return std::span<const u8>(buffer_.data(),
                               static_cast<usize>(received_bytes_));
  }

 private:
  std::array<u8, kEtpReassemblyCapacity> buffer_{};
  u32 pgn_{0U};
  u32 total_bytes_{0U};
  u32 total_packets_{0U};
  u32 next_packet_{0U};
  u32 received_bytes_{0U};
  u8 granted_packets_{0U};
  u8 window_packets_{0U};
  u8 packets_in_window_{0U};
  EtpState state_{EtpState::idle};
};

}  // namespace embedded::proto::fieldbus
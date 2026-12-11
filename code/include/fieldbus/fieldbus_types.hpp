// ===========================================================================
//  fieldbus/fieldbus_types.hpp — shared error contract for Volume V.
//
//  The five fieldbus chapters (PROFIBUS, DeviceNet/CIP, HART, BACnet MS/TP,
//  ISO 11783) all live in embedded::proto::fieldbus. SPEC.md §16 reserves one
//  error type for that namespace, so the enumeration lives here and each
//  chapter includes this header instead of declaring its own.
//
//  The enumerators are ordered by the stage that rejects a request, not by
//  severity. `none = 0` is the healthy value. Values are stable for logging;
//  new codes are appended at the end of their group.
// ===========================================================================
#pragma once

#include "embedded/types.hpp"

namespace embedded::proto::fieldbus {

enum class FieldbusError : u8 {
  none = 0,

  // ---- frame syntax and decoding -----------------------------------------
  bad_delimiter = 1,
  bad_length,
  truncated,
  bad_preamble,
  preamble_short,
  bad_address,
  bad_checksum,
  fcs_mismatch,
  bad_header_crc,
  bad_data_crc,
  bad_tag,
  bad_pgn,

  // ---- topology, addressing, and the token ring -------------------------
  invalid_mac,
  duplicate_mac,
  duplicate_station,
  station_table_full,
  bad_termination,
  cable_too_long,
  spur_too_long,
  no_active_station,
  unsupported_baud,
  bad_state,
  slot_too_small,
  timing_overflow,
  ttr_exceeded,
  token_hold_exceeded,
  token_lost,
  retry_exhausted,

  // ---- services, connections, and transport -----------------------------
  bad_service,
  unsupported,
  connection_closed,
  epr_timeout,
  fragment_error,
  timeout,
  sync_lost,
  tone_invalid,
  upload_state,
  object_id_collision,
  pool_overflow,
  etp_sequence,
  etp_window,
  ddop_conflict,
  address_claim,

  // ---- physical layer and intrinsic safety ------------------------------
  current_over_budget,
  energy_over_limit,
  voltage_out_of_range,
};

}  // namespace embedded::proto::fieldbus
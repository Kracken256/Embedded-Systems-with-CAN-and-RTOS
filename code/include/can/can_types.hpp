#pragma once
// ---------------------------------------------------------------------------
//  Aggregator for the CAN vocabulary.
//
//  A chapter includes this header when it needs identifiers, frames, and bit
//  timing together. The individual headers remain the single definition of
//  each type; this file adds no declarations of its own.
// ---------------------------------------------------------------------------

#include "can/bit_timing.hpp"
#include "can/frame.hpp"
#include "can/id.hpp"
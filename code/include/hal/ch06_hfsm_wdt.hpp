#pragma once
// ---------------------------------------------------------------------------
//  Bare-metal patterns: hierarchical state machine, watchdog window contract,
//  progress bitmap, and a wear-levelled flash fault log.
//
//  The core invariant is stated once and enforced by every type below: a
//  watchdog may be refreshed only when every monitored activity has reported
//  progress since the previous refresh, and only inside the refresh window.
//
//  The code is header-only, freestanding C++20. It has no exceptions, no RTTI,
//  no virtual dispatch in the dispatch path, and no dynamic allocation:
//    - Hfsm stores the active state in a std::variant and dispatches with
//      std::visit, which compiles to an index switch, not a virtual call.
//    - WatchdogWindow evaluates the IWDG timeout and the WWDG refresh window
//      from register parameters; it never touches a peripheral on the host.
//    - ProgressBitmap is 64 bits of history plus 64 bits of per-window
//      advancement, so a checkpoint from a previous window cannot authorize a
//      refresh.
//    - FaultLog models a two-page flash pool, including torn records and wear
//      levelling, without a real flash controller.
//
//  MISRA C++:2023 intent: every narrowing conversion is an explicit cast; no
//  pointer arithmetic beyond array bounds; no reinterpret_cast; scoped enums
//  with fixed underlying types; no magic number appears twice (register keys
//  are named enumerators).
// ---------------------------------------------------------------------------

#include <array>
#include <optional>
#include <span>
#include <type_traits>
#include <variant>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::hal {

// ---------------------------------------------------------------------------
//  Events, states, and the transition table
//
//  The table is the single source of truth. A state's handle() is a constexpr
//  lookup in this table, so the prose table, the code table, and the host test
//  cannot disagree.
// ---------------------------------------------------------------------------
enum class Event : u8 {
  start,
  stop,
  fault,
  recover,
  tick,
  reset,
};

enum class StateId : u8 {
  idle,
  running,
  faulted,
  recovering,
};

struct TransitionEntry {
  StateId source;
  Event event;
  StateId target;
};

inline constexpr std::array<TransitionEntry, 9> kTransitionTable{{
    {StateId::idle, Event::start, StateId::running},
    {StateId::idle, Event::fault, StateId::faulted},
    {StateId::running, Event::stop, StateId::idle},
    {StateId::running, Event::fault, StateId::faulted},
    {StateId::running, Event::reset, StateId::idle},
    {StateId::faulted, Event::recover, StateId::recovering},
    {StateId::faulted, Event::reset, StateId::idle},
    {StateId::recovering, Event::tick, StateId::running},
    {StateId::recovering, Event::fault, StateId::faulted},
}};

inline constexpr std::array<StateId, 4> kStateList{
    StateId::idle, StateId::running, StateId::faulted, StateId::recovering};

// Hierarchy is event inheritance: Recovering is a substate of Faulted, so an
// event that Recovering does not handle itself is offered to its parent. The
// reset arrow is therefore written once, on Faulted, and inherited by
// Recovering. A state with no parent returns std::nullopt.
inline constexpr std::array<std::optional<StateId>, 4> kParentTable{
    std::nullopt, std::nullopt, std::nullopt, StateId::faulted};

[[nodiscard]] constexpr std::optional<StateId> parent_of(
    StateId state) noexcept {
  const usize index = static_cast<usize>(state);
  if (index >= kParentTable.size()) {
    return std::nullopt;
  }
  return kParentTable[index];
}

[[nodiscard]] constexpr std::optional<StateId> next_exact(
    StateId source, Event event) noexcept {
  for (const TransitionEntry& entry : kTransitionTable) {
    if (entry.source == source && entry.event == event) {
      return entry.target;
    }
  }
  return std::nullopt;
}

[[nodiscard]] constexpr std::optional<StateId> next_state(
    StateId source, Event event) noexcept {
  const std::optional<StateId> direct = next_exact(source, event);
  if (direct.has_value()) {
    return direct;
  }
  const std::optional<StateId> parent = parent_of(source);
  if (parent.has_value()) {
    return next_exact(*parent, event);
  }
  return std::nullopt;
}

// The four state structs carry only entry and exit actions. A transition is
// requested by returning a target id; Hfsm turns that id into the next variant
// alternative after it has run the exit action of the current one.
struct Idle {
  constexpr void on_entry() noexcept {}
  constexpr void on_exit() noexcept {}
  [[nodiscard]] constexpr std::optional<StateId> handle(
      Event event) const noexcept {
    return next_state(StateId::idle, event);
  }
};

struct Running {
  constexpr void on_entry() noexcept {}
  constexpr void on_exit() noexcept {}
  [[nodiscard]] constexpr std::optional<StateId> handle(
      Event event) const noexcept {
    return next_state(StateId::running, event);
  }
};

struct Faulted {
  constexpr void on_entry() noexcept {}
  constexpr void on_exit() noexcept {}
  [[nodiscard]] constexpr std::optional<StateId> handle(
      Event event) const noexcept {
    return next_state(StateId::faulted, event);
  }
};

struct Recovering {
  constexpr void on_entry() noexcept {}
  constexpr void on_exit() noexcept {}
  [[nodiscard]] constexpr std::optional<StateId> handle(
      Event event) const noexcept {
    return next_state(StateId::recovering, event);
  }
};

enum class Action : u8 {
  none,
  entry,
  exit,
};

// ---------------------------------------------------------------------------
//  Hfsm — a hierarchical state machine with run-to-completion dispatch.
//
//  The variant stores the active state inline: sizeof(Hfsm) is the size of the
//  largest state plus the discriminator plus three counters. std::visit
//  compiles to a jump table on the discriminator; there is no vtable, no type
//  identification at run time, and no allocation. Adding a state is a compile
//  error in make_state() until the new alternative is handled.
//
//  Only concrete states are stored. Hierarchy is behavioral: Recovering
//  inherits Faulted's reset transition through next_state(), which walks to the
//  parent when the child has no matching row. Entry and exit actions run for
//  the concrete state only; the book states that simplification and uses it to
//  keep the dispatch cost constant.
// ---------------------------------------------------------------------------
class Hfsm {
 public:
  using State = std::variant<Idle, Running, Faulted, Recovering>;

  // state_id() casts the variant index to StateId. That is only valid if the
  // alternative order and the enumerator order are the same contract. The
  // assertions turn a future edit that breaks the order into a compile error.
  static_assert(std::is_same_v<std::variant_alternative_t<0, State>, Idle>);
  static_assert(std::is_same_v<std::variant_alternative_t<1, State>, Running>);
  static_assert(std::is_same_v<std::variant_alternative_t<2, State>, Faulted>);
  static_assert(
      std::is_same_v<std::variant_alternative_t<3, State>, Recovering>);
  static_assert(std::variant_size_v<State> == kStateList.size());

  Hfsm() noexcept {
    std::visit([](auto& state) { state.on_entry(); }, state_);
    ++entry_count_;
    last_action_ = Action::entry;
    ++sequence_;
  }

  // Run-to-completion dispatch: exit action, state change, entry action. An
  // event with no table entry is ignored; it does not consume a transition and
  // does not run any action.
  void dispatch(Event event) noexcept {
    const std::optional<StateId> target =
        std::visit([event](const auto& state) { return state.handle(event); },
                   state_);
    if (!target.has_value()) {
      return;
    }

    std::visit([](auto& state) { state.on_exit(); }, state_);
    last_action_ = Action::exit;
    ++exit_count_;
    ++sequence_;

    state_ = make_state(*target);
    std::visit([](auto& state) { state.on_entry(); }, state_);
    last_action_ = Action::entry;
    ++entry_count_;
    ++sequence_;
  }

  [[nodiscard]] StateId state_id() const noexcept {
    return static_cast<StateId>(state_.index());
  }

  [[nodiscard]] const State& state() const noexcept { return state_; }

  [[nodiscard]] u32 entry_count() const noexcept { return entry_count_; }
  [[nodiscard]] u32 exit_count() const noexcept { return exit_count_; }

  // Monotonic action counter: it advances once per entry or exit action, so a
  // transition adds two and construction adds one.
  [[nodiscard]] u32 sequence() const noexcept { return sequence_; }

  [[nodiscard]] Action last_action() const noexcept { return last_action_; }

  [[nodiscard]] static constexpr usize state_count() noexcept {
    return kStateList.size();
  }

 private:
  [[nodiscard]] static State make_state(StateId id) noexcept {
    switch (id) {
      case StateId::idle:
        break;
      case StateId::running:
        return Running{};
      case StateId::faulted:
        return Faulted{};
      case StateId::recovering:
        return Recovering{};
    }
    return Idle{};
  }

  // Declaration order is chosen for the Cortex-M ABI: the three 32-bit
  // counters come first, then the action tag, then the two-byte variant, so
  // the object is 16 bytes instead of 20 with padding after the variant.
  u32 entry_count_{0u};
  u32 exit_count_{0u};
  u32 sequence_{0u};
  Action last_action_{Action::none};
  State state_{Idle{}};
};

// ---------------------------------------------------------------------------
//  WatchdogWindow — IWDG and WWDG timing contract.
//
//  IWDG: t = (4 * 2^PR * (RL + 1)) / f_LSI, with PR in 0..6 and RL in 0..4095.
//  WWDG: one counter tick is 4096 * 2^WDGTB PCLK cycles. The counter reloads to
//  0x7F and resets the device when it reaches 0x3F, so a refresh is legal only
//  while the counter is in [0x40, window].
// ---------------------------------------------------------------------------
class WatchdogWindow {
 public:
  // Register keys. 0x5555 opens PR/RLR for writing, 0xAAAA reloads the counter,
  // 0xCCCC starts the LSI watchdog. Once 0xCCCC is written there is no stop
  // path in the peripheral: this API deliberately exposes none either.
  enum class IwdgKey : u16 {
    unlock = 0x5555u,
    refresh = 0xAAAAu,
    start = 0xCCCCu,
  };

  static constexpr u8 kCounterReload = 0x7Fu;
  static constexpr u8 kCounterReset = 0x3Fu;
  static constexpr u8 kEarlyWakeup = 0x40u;

  struct IwdgConfig {
    u32 lsi_hz{32'000u};
    u8 prescaler_exp{0u};
    u16 reload{4'095u};
    u16 window{0x0FFFu};

    [[nodiscard]] constexpr u32 prescaler_divisor() const noexcept {
      return 4u * (u32{1} << prescaler_exp);
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
      return lsi_hz != 0u && prescaler_exp <= 6u && reload <= 0x0FFFu &&
             window <= reload && timeout_ms() != 0u;
    }

    // Integer milliseconds, truncated. The rounding rule is part of the
    // contract: the watchdog expires no later than the truncated value.
    [[nodiscard]] constexpr u32 timeout_ms() const noexcept {
      const u64 ticks = static_cast<u64>(prescaler_divisor()) *
                        (static_cast<u64>(reload) + 1u);
      return static_cast<u32>((ticks * 1'000u) / static_cast<u64>(lsi_hz));
    }

    // Window option: a reload while the counter is still above WIN resets the
    // device. The earliest legal refresh is when the counter has fallen from
    // RL to WIN. WIN = RL (the reset value) disables the lower bound.
    [[nodiscard]] constexpr u32 early_ms() const noexcept {
      if (window >= reload) {
        return 0u;
      }
      const u64 ticks = static_cast<u64>(prescaler_divisor()) *
                        static_cast<u64>(reload - window);
      return static_cast<u32>((ticks * 1'000u) / static_cast<u64>(lsi_hz));
    }

    [[nodiscard]] constexpr u32 window_ms() const noexcept {
      return timeout_ms() - early_ms();
    }

    [[nodiscard]] constexpr bool can_refresh(u32 elapsed_ms) const noexcept {
      return elapsed_ms >= early_ms() && elapsed_ms < timeout_ms();
    }
  };

  struct WwdgConfig {
    u32 pclk_hz{2'048'000u};
    u8 prescaler_exp{0u};
    u8 counter{kCounterReload};
    u8 window{0x5Fu};

    // One tick is 4096 * 2^WDGTB PCLK1 cycles. WDGTB is three bits on
    // STM32G4, so the prescaler runs from 1 to 128. The public unit is one
    // millisecond; a configuration whose tick truncates to zero is rejected
    // rather than silently collapsing the window.
    [[nodiscard]] constexpr u32 tick_ms() const noexcept {
      const u64 cycles = 4'096u * (static_cast<u64>(1u) << prescaler_exp);
      return static_cast<u32>((cycles * 1'000u) / static_cast<u64>(pclk_hz));
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
      return pclk_hz != 0u && prescaler_exp <= 7u &&
             counter >= kEarlyWakeup && counter <= kCounterReload &&
             window >= kEarlyWakeup && window <= counter && tick_ms() != 0u;
    }

    // Earliest legal refresh: the counter has just fallen from its reload
    // value to the window value.
    [[nodiscard]] constexpr u32 early_ms() const noexcept {
      return static_cast<u32>(counter - window) * tick_ms();
    }

    // Latest legal refresh: the counter is one tick above the reset guard.
    [[nodiscard]] constexpr u32 late_ms() const noexcept {
      return static_cast<u32>(counter - kEarlyWakeup) * tick_ms();
    }

    // Duration of the legal refresh band: from the moment the counter reaches
    // the window value to the last tick before it reaches the reset guard.
    [[nodiscard]] constexpr u32 window_ms() const noexcept {
      return static_cast<u32>(window - kEarlyWakeup) * tick_ms();
    }
  };

  constexpr WatchdogWindow(IwdgConfig iwdg, WwdgConfig wwdg) noexcept
      : iwdg_{iwdg}, wwdg_{wwdg} {}

  [[nodiscard]] constexpr const IwdgConfig& iwdg() const noexcept {
    return iwdg_;
  }

  [[nodiscard]] constexpr const WwdgConfig& wwdg() const noexcept {
    return wwdg_;
  }

  [[nodiscard]] constexpr u32 timeout_ms() const noexcept {
    return iwdg_.timeout_ms();
  }

  [[nodiscard]] constexpr u32 window_ms() const noexcept {
    return wwdg_.window_ms();
  }

  [[nodiscard]] constexpr u32 early_ms() const noexcept {
    return wwdg_.early_ms();
  }

  [[nodiscard]] constexpr u32 late_ms() const noexcept {
    return wwdg_.late_ms();
  }

  // The only place a refresh may be authorized. Every condition is required:
  // the progress contract is complete, the refresh is inside both window
  // lower bounds, it is no later than the WWDG late edge, and it has not run
  // past the IWDG deadline. A refresh that is early is as illegal as one that
  // is late.
  [[nodiscard]] constexpr bool can_refresh(u32 elapsed_ms,
                                           bool progress_complete) const noexcept {
    if (!progress_complete) {
      return false;
    }
    return elapsed_ms >= iwdg_.early_ms() && elapsed_ms >= early_ms() &&
           elapsed_ms <= late_ms() && elapsed_ms < timeout_ms();
  }

 private:
  IwdgConfig iwdg_{};
  WwdgConfig wwdg_{};
};

// ---------------------------------------------------------------------------
//  ProgressBitmap — 64 monitored activities, two masks, one generation.
//
//  seen      : history. A bit stays set once the activity has ever reported.
//  advanced  : liveness. A bit is set only by a report inside the current
//              window; clear() consumes the mask at each successful refresh.
//  generation: label of the current window; snapshot() records it so a
//              post-mortem can prove which window a report belonged to.
//
//  all_marked() requires both masks. The history-only test is the bug this
//  type exists to prevent: a task that dies after its first report would keep
//  authorizing refreshes forever.
// ---------------------------------------------------------------------------
class ProgressBitmap {
 public:
  static constexpr usize kCapacity = 64u;
  using Word = std::array<u32, 2>;

  struct Snapshot {
    Word seen;
    Word advanced;
    u32 generation;
  };

  constexpr ProgressBitmap() noexcept = default;

  void mark(u8 task) noexcept {
    if (static_cast<usize>(task) >= kCapacity) {
      return;
    }
    const usize word = static_cast<usize>(task) / 32u;
    const u32 offset = static_cast<u32>(task) % 32u;
    const u32 flag = u32{1} << offset;
    seen_[word] |= flag;
    advanced_[word] |= flag;
  }

  // An empty mask is a configuration error, not a licence to refresh: a
  // watchdog that monitors nothing must not report progress.
  [[nodiscard]] bool all_marked(const Word& required) const noexcept {
    if ((required[0] | required[1]) == 0u) {
      return false;
    }
    for (usize i = 0; i < required.size(); ++i) {
      if ((seen_[i] & required[i]) != required[i]) {
        return false;
      }
      if ((advanced_[i] & required[i]) != required[i]) {
        return false;
      }
    }
    return true;
  }

  // Consume the current window. History is preserved; liveness is not.
  void clear() noexcept {
    advanced_.fill(0u);
    ++generation_;
  }

  [[nodiscard]] Snapshot snapshot() const noexcept {
    return Snapshot{seen_, advanced_, generation_};
  }

  [[nodiscard]] const Word& seen() const noexcept { return seen_; }
  [[nodiscard]] u32 generation() const noexcept { return generation_; }

 private:
  Word seen_{};
  Word advanced_{};
  u32 generation_{0u};
};

// ---------------------------------------------------------------------------
//  FaultLog — append-only records in a simulated two-page flash pool.
//
//  A record is valid only if the magic, the commit word, and the CRC agree.
//  The write order is: claim the slot, fill the payload, store the CRC, then
//  store the commit word. A power failure before the commit leaves a torn
//  record that recovery ignores. A power failure after the commit leaves a
//  complete record whose CRC has already been verified.
//
//  Wear levelling: the active page is filled first; the next append moves to
//  the other erased page. When both pages are full, append() reports full and
//  compact() keeps the newest kRecordsPerPage records: it collects the valid
//  records, sorts oldest-first, erases the destination, copies the kept
//  records, and erases the source last. The source stays readable until the
//  copy is complete. Each page sees one erase per full pool cycle.
// ---------------------------------------------------------------------------
enum class FaultLogError : u8 {
  none = 0,
  full,
  erased,
  crc_mismatch,
  torn_record,
};

template <usize PageRecords>
class FaultLog {
 public:
  static_assert(PageRecords >= 2u, "a fault log page needs at least two records");
  static_assert(PageRecords <= 16u, "a fault log page is a small static page");

  static constexpr usize kRecordsPerPage = PageRecords;
  static constexpr usize kPagePool = 2u;
  static constexpr usize kCapacity = PageRecords * kPagePool;

  static constexpr u32 kMagic = 0x464C'4F47u;      // "FLOG"
  static constexpr u32 kCommitWord = 0xA5A5'5A5Au;

  struct Record {
    u32 magic{0u};
    u32 sequence{0u};
    u32 code{0u};
    u32 detail{0u};
    u32 crc{0u};
    u32 commit{0u};
  };

  FaultLog() noexcept = default;

  // CRC-32 (reflected, polynomial 0xEDB88320), the same check value used by
  // the flash record and by the ISO-TP frame check in Chapter 17.
  [[nodiscard]] static constexpr u32 crc32(std::span<const u8> data) noexcept {
    u32 crc = 0xFFFF'FFFFu;
    for (usize i = 0; i < data.size(); ++i) {
      crc ^= static_cast<u32>(data[i]);
      for (usize bit_index = 0; bit_index < 8u; ++bit_index) {
        const u32 lsb = crc & 1u;
        crc >>= 1u;
        if (lsb != 0u) {
          crc ^= 0xEDB8'8320u;
        }
      }
    }
    return ~crc;
  }

  [[nodiscard]] static constexpr u32 record_crc(const Record& record) noexcept {
    std::array<u8, 16> bytes{};
    const std::array<u32, 4> words{record.magic, record.sequence, record.code,
                                   record.detail};
    for (usize i = 0; i < words.size(); ++i) {
      const u32 word = words[i];
      bytes[i * 4u + 0u] = static_cast<u8>(word & 0xFFu);
      bytes[i * 4u + 1u] = static_cast<u8>((word >> 8u) & 0xFFu);
      bytes[i * 4u + 2u] = static_cast<u8>((word >> 16u) & 0xFFu);
      bytes[i * 4u + 3u] = static_cast<u8>((word >> 24u) & 0xFFu);
    }
    return crc32(bytes);
  }

  [[nodiscard]] static constexpr bool valid(const Record& record) noexcept {
    return record.magic == kMagic && record.commit == kCommitWord &&
           record.crc == record_crc(record);
  }

  // The host stand-in for a flash page: the test plays the role of the
  // power-fail injector by clearing a commit word or writing a wrapped
  // sequence number. Precondition: page < kPagePool, index < kRecordsPerPage.
  [[nodiscard]] Record& slot(usize page, usize index) noexcept {
    return pages_[page][index];
  }

  [[nodiscard]] const Record& slot(usize page, usize index) const noexcept {
    return pages_[page][index];
  }

  // Two-phase append. The returned sequence number is the record's identity;
  // the caller must check has_value() before using it.
  [[nodiscard]] Expected<u32, FaultLogError> append(u32 code,
                                                    u32 detail) noexcept {
    usize page = 0u;
    usize index = 0u;
    if (!find_free(page, index)) {
      return unexpected(FaultLogError::full);
    }

    Record& target = pages_[page][index];
    target = Record{kMagic, next_sequence_, code, detail, 0u, 0u};
    target.crc = record_crc(target);

    const Expected<void, FaultLogError> committed = commit(page, index);
    if (!committed.has_value()) {
      return unexpected(committed.error());
    }

    ++count_;
    active_ = page;
    const u32 sequence = next_sequence_;
    ++next_sequence_;
    return sequence;
  }

  // Publish a prepared slot. Committing a slot without the magic is an error,
  // not a silent write to an erased page.
  [[nodiscard]] Expected<void, FaultLogError> commit(usize page,
                                                     usize index) noexcept {
    if (page >= kPagePool || index >= kRecordsPerPage) {
      return unexpected(FaultLogError::erased);
    }
    Record& target = pages_[page][index];
    if (target.magic != kMagic) {
      return unexpected(FaultLogError::erased);
    }
    target.commit = kCommitWord;
    return {};
  }

  // Rebuild the in-memory view after a reset: count valid records, find the
  // newest sequence number, and resume numbering after it. A torn or corrupt
  // record is skipped, never repaired in place.
  [[nodiscard]] Expected<u32, FaultLogError> recover() noexcept {
    u32 valid_count = 0u;
    bool found = false;
    u32 newest = 0u;
    usize newest_page = 0u;

    for (usize page = 0u; page < kPagePool; ++page) {
      for (usize index = 0u; index < kRecordsPerPage; ++index) {
        const Record& record = pages_[page][index];
        if (!valid(record)) {
          continue;
        }
        ++valid_count;
        if (!found || is_newer(record.sequence, newest)) {
          newest = record.sequence;
          newest_page = page;
          found = true;
        }
      }
    }

    if (!found) {
      count_ = 0u;
      return unexpected(FaultLogError::erased);
    }

    count_ = valid_count;
    active_ = newest_page;
    next_sequence_ = newest + 1u;
    return valid_count;
  }

  // Merge the pool into one page, keeping the newest PageRecords entries. The
  // discarded records are the oldest, so the log is a sliding post-mortem
  // window rather than a lossless archive.
  //
  // Power-fail order: erase the destination, write the kept records there, and
  // erase the source only after the destination is complete. The source page
  // stays readable until the copy exists, so a reset during the copy leaves
  // the previous log intact and a torn destination is ignored by recover().
  // A reset after the copy but before the source erase leaves duplicate
  // sequences; the next compaction removes them by sequence equality.
  [[nodiscard]] Expected<u32, FaultLogError> compact() noexcept {
    std::array<Record, kCapacity> collected{};
    usize n = 0u;
    for (usize page = 0u; page < kPagePool; ++page) {
      for (usize index = 0u; index < kRecordsPerPage; ++index) {
        if (valid(pages_[page][index])) {
          collected[n] = pages_[page][index];
          ++n;
        }
      }
    }

    if (n == 0u) {
      return unexpected(FaultLogError::erased);
    }

    // Insertion sort by sequence, oldest first. The pool is at most 32
    // records, so the quadratic term is bounded by a compile-time constant.
    // Prev is shifted right when it is newer than the key; that leaves the
    // oldest record at index 0 and the newest at index n - 1.
    for (usize i = 1u; i < n; ++i) {
      const Record key = collected[i];
      usize j = i;
      while (j > 0u && is_newer(collected[j - 1u].sequence, key.sequence)) {
        collected[j] = collected[j - 1u];
        --j;
      }
      collected[j] = key;
    }

    // Duplicates sort next to each other. Sequence is the record identity, so
    // keep the first copy of a sequence and drop the rest.
    usize unique = 1u;
    for (usize i = 1u; i < n; ++i) {
      if (collected[i].sequence != collected[unique - 1u].sequence) {
        collected[unique] = collected[i];
        ++unique;
      }
    }
    n = unique;

    const usize keep = (n < kRecordsPerPage) ? n : kRecordsPerPage;
    const usize destination = (active_ + 1u) % kPagePool;
    const usize source = active_;

    erase_page(destination);
    for (usize i = 0u; i < keep; ++i) {
      pages_[destination][i] = collected[n - keep + i];
    }
    erase_page(source);

    active_ = destination;
    count_ = static_cast<u32>(keep);
    next_sequence_ = pages_[destination][keep - 1u].sequence + 1u;
    return static_cast<u32>(keep);
  }

  [[nodiscard]] Expected<Record, FaultLogError> latest() const noexcept {
    bool found = false;
    Record newest{};
    for (usize page = 0u; page < kPagePool; ++page) {
      for (usize index = 0u; index < kRecordsPerPage; ++index) {
        const Record& record = pages_[page][index];
        if (!valid(record)) {
          continue;
        }
        if (!found || is_newer(record.sequence, newest.sequence)) {
          newest = record;
          found = true;
        }
      }
    }
    if (!found) {
      return unexpected(FaultLogError::erased);
    }
    return newest;
  }

  [[nodiscard]] u32 count() const noexcept { return count_; }
  [[nodiscard]] usize active_page() const noexcept { return active_; }

 private:
  // Wrap-safe ordering: a sequence number is newer than another when the
  // signed difference is positive. This is the standard serial-number
  // comparison and is correct for any two records fewer than 2^31 apart.
  [[nodiscard]] static constexpr bool is_newer(u32 lhs, u32 rhs) noexcept {
    return static_cast<i32>(lhs - rhs) > 0;
  }

  [[nodiscard]] bool find_free(usize& page, usize& index) const noexcept {
    const std::array<usize, kPagePool> order{active_,
                                             (active_ + 1u) % kPagePool};
    for (usize p = 0u; p < order.size(); ++p) {
      const usize candidate = order[p];
      for (usize i = 0u; i < kRecordsPerPage; ++i) {
        if (pages_[candidate][i].magic != kMagic) {
          page = candidate;
          index = i;
          return true;
        }
      }
    }
    return false;
  }

  void erase_page(usize page) noexcept {
    pages_[page].fill(Record{});
  }

  std::array<std::array<Record, kRecordsPerPage>, kPagePool> pages_{};
  usize active_{0u};
  u32 count_{0u};
  u32 next_sequence_{1u};
};

}  // namespace embedded::hal
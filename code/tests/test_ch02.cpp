#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#include "embedded/types.hpp"
#include "hal/ch02_mmio_patterns.hpp"
#include "test_support.hpp"

namespace {

using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;
using embedded::hal::Access;
using embedded::hal::ConstexprTable;
using embedded::hal::PlacementBuffer;
using embedded::hal::PolicyPair;
using embedded::hal::PolicyRegister;
using embedded::hal::ReadOnce;
using embedded::hal::RegisterMap;
using embedded::hal::Uncached;
using embedded::hal::WriteOnly;

// ---------------------------------------------------------------------------
//  Host stand-ins for Register<...>
//
//  Each fake exposes the same static surface the real Register<...> exposes:
//  Value, address, width, access, read(), and write(). The difference is the
//  implementation: plain memory and counters instead of a volatile MMIO
//  access. A policy that emits one load or store therefore increments exactly
//  one counter, and a policy that accidentally emits a read-modify-write or a
//  second access is visible in the test.
// ---------------------------------------------------------------------------
struct FakeRegister {
  using Value = u32;

  static constexpr std::uintptr_t address = 0x4002'0000u;
  static constexpr u32 width = 4u;
  static constexpr Access access = Access::read_write;

  static inline u32 value = 0u;
  static inline u32 reads = 0u;
  static inline u32 writes = 0u;

  [[nodiscard]] static Value read() noexcept {
    ++reads;
    return value;
  }

  static void write(Value new_value) noexcept {
    ++writes;
    value = new_value;
  }

  static void reset() noexcept {
    value = 0u;
    reads = 0u;
    writes = 0u;
  }
};

struct ReadOnlyRegister {
  using Value = u16;

  static constexpr std::uintptr_t address = 0x4002'0010u;
  static constexpr u32 width = 2u;
  static constexpr Access access = Access::read_only;

  static inline u16 value = 0x1234u;

  [[nodiscard]] static Value read() noexcept { return value; }
};

struct WriteOnlyRegister {
  using Value = u32;

  static constexpr std::uintptr_t address = 0x4002'0014u;
  static constexpr u32 width = 4u;
  static constexpr Access access = Access::write_only;

  static inline u32 last = 0u;

  static void write(Value new_value) noexcept { last = new_value; }
};

// Status reads through ReadOnce and writes through WriteOnly: the two halves of
// the policy are independent, which is the point of the third template
// parameter.
using Status = PolicyRegister<FakeRegister, ReadOnce, WriteOnly>;

// Data is fully readable and writable through Uncached.
using Data = PolicyRegister<FakeRegister, Uncached, Uncached>;

// A read-only register may not carry a writable write policy.
using DeviceId = PolicyRegister<ReadOnlyRegister, ReadOnce, ReadOnce>;

// A write-only register may not carry a readable read policy.
using Command = PolicyRegister<WriteOnlyRegister, WriteOnly, WriteOnly>;

static_assert(std::is_empty_v<Status>, "policy views must have no data members");
static_assert(sizeof(Status) == 1u, "an empty policy view has size one");
static_assert(Status::readable && Status::writable);
static_assert(DeviceId::readable && !DeviceId::writable);
static_assert(Command::writable && !Command::readable);
static_assert(Status::address == 0x4002'0000u);
static_assert(Status::width == 4u);
static_assert(Status::access == Access::read_write);

struct EmptyPolicy {};

static_assert(sizeof(PolicyPair<EmptyPolicy, u32>) == sizeof(u32),
              "an empty policy must not widen the payload");

// ---------------------------------------------------------------------------
//  RegisterMap: base plus offset folded at compile time.
// ---------------------------------------------------------------------------
using Spi1Cr1 = RegisterMap<0x4001'3000u, 0x00u>;
using Spi1Sr = RegisterMap<0x4001'3000u, 0x08u>;

static_assert(Spi1Cr1::base == 0x4001'3000u);
static_assert(Spi1Cr1::offset == 0x00u);
static_assert(Spi1Cr1::address == 0x4001'3000u);
static_assert(Spi1Sr::address == 0x4001'3008u);
static_assert(std::is_empty_v<Spi1Cr1>);

// ---------------------------------------------------------------------------
//  ConstexprTable: a sorted std::array built in a constant expression.
// ---------------------------------------------------------------------------
struct ErrorEntry {
  u16 code;
  u8 severity;

  friend constexpr bool operator<(const ErrorEntry& left,
                                  const ErrorEntry& right) noexcept {
    return left.code < right.code;
  }
};

inline constexpr std::array<ErrorEntry, 5> kErrors{{
    {0x0101u, 1u},
    {0x0202u, 2u},
    {0x0303u, 3u},
    {0x0404u, 4u},
    {0x0505u, 5u},
}};

inline constexpr auto kErrorTable =
    ConstexprTable<ErrorEntry, 5>::make<kErrors>();

static_assert(kErrorTable.size() == 5u);
static_assert(kErrorTable.entries()[0].code == 0x0101u);
static_assert(kErrorTable.find_index(ErrorEntry{0x0303u, 0u}) == 2u);
static_assert(kErrorTable.find_index(ErrorEntry{0x0000u, 0u}) == 5u);
static_assert(kErrorTable.find_index(ErrorEntry{0x0999u, 0u}) == 5u);
static_assert(kErrorTable.contains(ErrorEntry{0x0505u, 0u}));
static_assert(!kErrorTable.contains(ErrorEntry{0x0999u, 0u}));
static_assert(kErrorTable.find(ErrorEntry{0x0505u, 0u}) == &kErrorTable[4]);

inline constexpr std::array<u16, 1> kSingleValue{{42u}};
inline constexpr auto kSingleTable =
    ConstexprTable<u16, 1>::make<kSingleValue>();

static_assert(kSingleTable.find_index(u16{42u}) == 0u);
static_assert(kSingleTable.find_index(u16{41u}) == 1u);
static_assert(kSingleTable.find_index(u16{43u}) == 1u);

// ---------------------------------------------------------------------------
//  PlacementBuffer: aligned static storage with an explicit lifetime.
// ---------------------------------------------------------------------------
struct alignas(8) Probe {
  static inline u32 constructions = 0u;
  static inline u32 destructions = 0u;

  u32 value;
  u8 tag;

  Probe(u32 initial_value, u8 initial_tag) noexcept
      : value{initial_value}, tag{initial_tag} {
    ++constructions;
  }

  ~Probe() noexcept { ++destructions; }
};

static_assert(alignof(Probe) == 8u);
static_assert(alignof(PlacementBuffer<Probe>) == alignof(Probe),
              "the buffer must preserve the payload alignment");
static_assert(sizeof(PlacementBuffer<Probe>) >= sizeof(Probe));
static_assert(std::is_standard_layout_v<PlacementBuffer<Probe>>);
static_assert(std::is_trivially_destructible_v<PlacementBuffer<Probe>>,
              "the buffer must not register a destructor at static scope");

void test_policy_register() {
  FakeRegister::reset();

  FakeRegister::value = 0x1234'5678u;
  CHECK(Status::read() == 0x1234'5678u);
  CHECK(FakeRegister::reads == 1u);
  CHECK(FakeRegister::writes == 0u);

  Status::write(0xA5A5'0001u);
  CHECK(FakeRegister::writes == 1u);
  CHECK(FakeRegister::reads == 1u);
  CHECK(FakeRegister::value == 0xA5A5'0001u);

  Data::write(0x0F0F'0F0Fu);
  CHECK(FakeRegister::writes == 2u);
  CHECK(Data::read() == 0x0F0F'0F0Fu);
  CHECK(FakeRegister::reads == 2u);

  CHECK(DeviceId::read() == u16{0x1234u});
  Command::write(0xDEAD'BEEFu);
  CHECK(WriteOnlyRegister::last == 0xDEAD'BEEFu);
}

void test_register_map() {
  CHECK(Spi1Cr1::address == 0x4001'3000u);
  CHECK(Spi1Sr::address == 0x4001'3008u);
  CHECK((Spi1Sr::address - Spi1Cr1::address) == 8u);
}

void test_constexpr_table() {
  CHECK(kErrorTable.find_index(ErrorEntry{0x0101u, 0u}) == 0u);
  CHECK(kErrorTable.find_index(ErrorEntry{0x0404u, 0u}) == 3u);
  CHECK(kErrorTable.find(ErrorEntry{0x0404u, 0u}) == &kErrorTable[3]);
  CHECK(kErrorTable.find_index(ErrorEntry{0x0000u, 0u}) == kErrorTable.size());
  CHECK(kErrorTable.find_index(ErrorEntry{0x0606u, 0u}) == kErrorTable.size());
  CHECK(!kErrorTable.contains(ErrorEntry{0x0606u, 0u}));

  const std::span<const ErrorEntry> view = kErrorTable.view();
  CHECK(view.size() == kErrorTable.size());
  CHECK(view[2].code == 0x0303u);
  CHECK(view[2].severity == 3u);
}

void test_placement_buffer() {
  Probe::constructions = 0u;
  Probe::destructions = 0u;

  PlacementBuffer<Probe> buffer;
  CHECK(!buffer.has_value());
  CHECK(!static_cast<bool>(buffer));
  CHECK(buffer.get() == nullptr);

  Probe& first = buffer.emplace(0xDEAD'BEEFu, u8{7});
  CHECK(buffer.has_value());
  CHECK(static_cast<bool>(buffer));
  CHECK(buffer.get() == &first);
  CHECK(first.value == 0xDEAD'BEEFu);
  CHECK(first.tag == u8{7});
  CHECK(Probe::constructions == 1u);
  CHECK(Probe::destructions == 0u);

  Probe& second = buffer.emplace(0x1234'5678u, u8{9});
  CHECK(buffer.get() == &second);
  CHECK(second.value == 0x1234'5678u);
  CHECK(second.tag == u8{9});
  CHECK(Probe::constructions == 2u);
  CHECK(Probe::destructions == 1u);

  buffer.destroy();
  CHECK(!buffer.has_value());
  CHECK(buffer.get() == nullptr);
  CHECK(Probe::destructions == 2u);

  buffer.destroy();
  CHECK(Probe::destructions == 2u);
}

}  // namespace

int main() {
  test_policy_register();
  test_register_map();
  test_constexpr_table();
  test_placement_buffer();
  return embedded::test::finish("test_ch02");
}
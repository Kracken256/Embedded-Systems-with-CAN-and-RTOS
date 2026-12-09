#include <array>

#include "boot/startup.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;

constexpr usize kDataWords = 4;
constexpr usize kBssWords = 6;
constexpr usize kVectorWords = 4;

// The vector table must be at least 128-byte aligned. alignas makes the host
// test obey the same contract that the linker script's ALIGN() directive
// enforces on the target.
alignas(boot::kVectorAlignment) std::array<u32, kVectorWords> g_vector_load{
    0x2000'1000u, 0x0800'0101u, 0x0800'0201u, 0x0800'0301u};
alignas(boot::kVectorAlignment) std::array<u32, kVectorWords> g_vector_ram{};

std::array<u32, kDataWords> g_data_load{0x1122'3344u, 0x5566'7788u,
                                        0x99AA'BBCCu, 0xDDEE'FF00u};
std::array<u32, kDataWords> g_data_ram{};

// Poison, not zero: a startup that forgets .bss leaves a recognizable pattern.
std::array<u32, kBssWords> g_bss{0xDEAD'BEEFu, 0xDEAD'BEEFu, 0xDEAD'BEEFu,
                                 0xDEAD'BEEFu, 0xDEAD'BEEFu, 0xDEAD'BEEFu};

struct Trace {
  bool interrupts_disabled;
  bool interrupts_enabled;
  bool fpu_enabled;
  bool constructors_ran;
  bool fpu_ready_for_constructors;
  const void* vector_address;
  u32 vector_word_seen_at_publish;
};

Trace g_trace{};

void disable_interrupts() noexcept {
  g_trace.interrupts_disabled = true;
  g_trace.interrupts_enabled = false;
}

void set_vector_table(const void* address) noexcept {
  g_trace.vector_address = address;
  g_trace.vector_word_seen_at_publish = g_vector_ram[1];
}

void enable_fpu() noexcept {
  g_trace.fpu_enabled = true;
}

void run_constructors() noexcept {
  g_trace.constructors_ran = true;
  g_trace.fpu_ready_for_constructors = g_trace.fpu_enabled;
}

void enable_interrupts() noexcept {
  g_trace.interrupts_enabled = true;
}

constexpr boot::BootHooks kHooks{disable_interrupts, set_vector_table,
                                 enable_fpu,         run_constructors,
                                 enable_interrupts};

boot::BootConfig make_config() noexcept {
  return boot::BootConfig{
      boot::DataRegion{g_data_ram.data(), g_data_ram.size(),
                       g_data_load.data(), g_data_load.size()},
      boot::ZeroRegion{g_bss.data(), g_bss.size()},
      boot::VectorTable{g_vector_ram.data(), g_vector_ram.size(),
                        g_vector_load.data(), g_vector_load.size()},
  };
}

void reset_state() noexcept {
  g_data_ram.fill(0u);
  g_bss.fill(0xDEAD'BEEFu);
  g_vector_ram.fill(0u);
  g_trace = Trace{};
}

bool all_zero(const std::array<u32, kBssWords>& words) noexcept {
  for (const u32 word : words) {
    if (word != 0u) {
      return false;
    }
  }
  return true;
}

}  // namespace

int main() {
  reset_state();
  {
    const auto result = boot::run(make_config(), kHooks);
    CHECK(result.has_value());
    CHECK(result.value().data_words == kDataWords);
    CHECK(result.value().bss_words == kBssWords);
    CHECK(result.value().vector_words == kVectorWords);

    CHECK(g_data_ram == g_data_load);
    CHECK(g_data_load[0] == 0x1122'3344u);
    CHECK(all_zero(g_bss));
    CHECK(g_vector_ram == g_vector_load);

    CHECK(g_trace.interrupts_disabled);
    CHECK(g_trace.interrupts_enabled);
    CHECK(g_trace.fpu_enabled);
    CHECK(g_trace.constructors_ran);
    CHECK(g_trace.fpu_ready_for_constructors);
    CHECK(g_trace.vector_address == g_vector_ram.data());
    CHECK(g_trace.vector_word_seen_at_publish == g_vector_load[1]);
  }

  // A mismatch must be rejected before any region is touched and before the
  // interrupt gate is changed. Validation is the first phase of the contract.
  reset_state();
  {
    auto config = make_config();
    config.data.destination_words = kDataWords - 1u;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::data_size_mismatch);
    CHECK(!g_trace.interrupts_disabled);
    CHECK(g_data_ram[0] == 0u);
  }

  reset_state();
  {
    auto config = make_config();
    config.vector.source_words = kVectorWords - 1u;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::vector_size_mismatch);
    CHECK(!g_trace.interrupts_disabled);
  }

  reset_state();
  {
    auto config = make_config();
    config.vector.destination_words = 1u;
    config.vector.source_words = 1u;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::vector_too_small);
    CHECK(!g_trace.interrupts_disabled);
    CHECK(g_vector_ram[0] == 0u);
  }

  reset_state();
  {
    auto config = make_config();
    config.data.source = nullptr;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::null_region);
  }

  reset_state();
  {
    auto config = make_config();
    config.vector.source = nullptr;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::null_region);
  }

  reset_state();
  {
    auto config = make_config();
    config.vector.destination_words = boot::kMaxVectorWords + 1u;
    config.vector.source_words = boot::kMaxVectorWords + 1u;
    const auto result = boot::run(config, kHooks);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::vector_too_large);
  }

  reset_state();
  {
    const boot::BootHooks incomplete{disable_interrupts, nullptr, enable_fpu,
                                     run_constructors, enable_interrupts};
    const auto result = boot::run(make_config(), incomplete);
    CHECK(!result.has_value());
    CHECK(result.error() == boot::BootError::missing_hook);
    CHECK(!g_trace.interrupts_disabled);
  }

  // Successful boot idempotence is not required; a second reset would restart
  // the whole sequence. What matters is that the source of .data is immutable
  // and that the vector word observed at publication is the copied one.
  reset_state();
  {
    const auto result = boot::run(make_config(), kHooks);
    CHECK(result.has_value());
    CHECK(g_vector_ram[1] == 0x0800'0101u);
    CHECK(g_trace.vector_word_seen_at_publish == 0x0800'0101u);
  }

  return embedded::test::finish("test_boot_sequence");
}
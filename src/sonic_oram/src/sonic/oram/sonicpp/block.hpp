#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sonic/obliv/ops/core_ops.hpp"

namespace sn::oram::sonicpp {

inline constexpr std::uint32_t dummy_address = UINT32_MAX;

struct location {
  std::uint32_t address = dummy_address;
  std::uint32_t leaf = 0;

  std::uint64_t lookup_key() const {
    constexpr std::uint64_t no_match = UINT64_MAX;
    return obliv::ct_select<std::uint64_t>(no_match, address, address == dummy_address);
  }
};

namespace detail {

template <std::size_t Bytes> struct alignas(8) block {
  static_assert(Bytes > 0 && Bytes % 8 == 0);
  using value = std::array<std::uint8_t, Bytes>;

  location position;
  value data{};
};

struct slot_range {
  std::uint32_t first;
  std::uint32_t end;
};

template <class Record> struct alignas(sizeof(Record) + sizeof(slot_range) <= 32 ? 32 : 64) eviction_slot {
  slot_range eligible;
  Record block;

  std::uint32_t key() const { return eligible.first; }
};

} // namespace detail
} // namespace sn::oram::sonicpp

#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "sonic/obliv/ops/int_ops.hpp"
#include "sonic/oram/sonicpp/block.hpp"
#include "sonic/oram/sonicpp/geometry.hpp"
#include "sonic/sortshuffle/ser/odd_even.hpp"
#include "sonic/sortshuffle/ser/orshuffle.hpp"
#include "sonic/sortshuffle/ser/waksman.hpp"

namespace sn::oram::sonicpp::detail {

class placement {
public:
  explicit placement(const geometry& g) :
      moves_(g.eviction_slots()), marks_(g.eviction_slots()), prefix_(g.eviction_slots() + 1) {}

  template <class Record> bool pack(const geometry& g, std::size_t suffix, std::span<eviction_slot<Record>> slots) {
    for (auto& slot : slots) {
      slot.eligible = eligible_slots(g, suffix, slot.block.position);
    }
    sortshuffle::ser::odd_even_merge_sort(slots);

    const auto stash_count = assign_deepest_slots(slots);
    expand_into_slots(slots);

    if (g.paths_per_subtree > 1) {
      collect_stash_blocks(slots, g.slots_per_path());
    }
    return stash_count <= g.stash_size;
  }

private:
  static constexpr std::uint32_t occupied_flag = 1U << 31;
  static constexpr std::uint32_t stash_flag = 1U << 30;
  static constexpr std::uint32_t dummy_slot = UINT32_MAX;

  static slot_range eligible_slots(const geometry& g, std::size_t scheduled_suffix, location position) {
    const auto path = g.path_prefix(position.leaf);
    const auto path_begin = path * g.slots_per_path();
    const std::uint32_t path_end = path_begin + g.slots_per_path();

    const auto differing_bits = g.leaf_suffix(position.leaf) ^ scheduled_suffix;
    const auto levels_up = obliv::ct_log2((differing_bits << 1) | 1);
    const std::uint32_t deepest_slot = path_begin + levels_up * g.bucket_size;
    const bool dummy = position.address == dummy_address;

    return {obliv::ct_select(dummy_slot, deepest_slot, dummy), path_end};
  }

  std::uint32_t assign_deepest_slots(const auto& slots) {
    std::uint32_t next_free = 0;
    std::uint32_t stash_count = 0;
    for (std::uint32_t i = 0; i < slots.size(); ++i) {
      const auto [first_eligible, path_end] = slots[i].eligible;
      const auto slot = obliv::ct_max(next_free, first_eligible);
      const bool path_full = obliv::ct_eq(slot, path_end);

      const auto destination = slot + stash_count;
      const auto offset = destination - i;
      const auto flags = occupied_flag | obliv::ct_select(stash_flag, 0u, path_full);
      moves_[i] = obliv::ct_select(0u, offset | flags, first_eligible == dummy_slot);

      next_free = slot + obliv::ct_lt(slot, path_end);
      stash_count += path_full;
    }
    return stash_count;
  }

  void expand_into_slots(auto slots) {
    for (auto step = std::bit_floor(moves_.size() - 1); step > 0; step /= 2) {
      for (auto i = moves_.size(); i-- > step;) {
        auto& source = moves_[i - step];
        auto& destination = moves_[i];
        const bool move_right = (source & step) != 0;
        const auto moved_bits = source & (0u - move_right);
        destination |= moved_bits;
        source ^= moved_bits;
      }
    }

    for (std::size_t i = 0; i < marks_.size(); ++i) {
      marks_[i] = (moves_[i] & occupied_flag) != 0;
    }
    sortshuffle::ser::orshuffle::oruncompact(slots.data(), slots.size(), marks_.data(), prefix_.data());
  }

  void collect_stash_blocks(auto slots, std::size_t slots_per_path) {
    auto remaining = slots.subspan(slots_per_path);
    for (std::size_t i = 0; i < remaining.size(); ++i) {
      marks_[i] = (moves_[slots_per_path + i] & stash_flag) == 0;
    }
    sortshuffle::ser::orshuffle::orcompact(remaining.data(), remaining.size(), marks_.data(), prefix_.data());
  }

  std::vector<std::uint32_t> moves_;
  std::vector<std::uint8_t> marks_;
  std::vector<std::uint32_t> prefix_;
};

class indirect_placement {
  struct indexed_position {
    location position;
    std::uint32_t source_index;
  };

public:
  explicit indirect_placement(const geometry& g) :
      placement_(g), indices_(g.eviction_slots()), network_(g.eviction_slots()) {}

  template <class Record> bool pack(const geometry& g, std::size_t suffix, std::span<eviction_slot<Record>> slots) {
    for (std::uint32_t i = 0; i < slots.size(); ++i) {
      indices_[i].block = {slots[i].block.position, i};
    }

    const bool fits = placement_.pack(g, suffix, std::span(indices_));
    network_.permute(slots, indices_, [](const auto& slot) { return slot.block.source_index; });
    return fits;
  }

private:
  placement placement_;
  std::vector<eviction_slot<indexed_position>> indices_;
  sortshuffle::ser::waksman network_;
};

} // namespace sn::oram::sonicpp::detail

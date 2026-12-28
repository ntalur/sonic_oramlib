#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

#include "sonic/oram/sonicpp/placement.hpp"
#include "sonic/oram/sonicpp/subtree.hpp"

namespace sn::oram::sonicpp::detail {

template <std::size_t Bytes> class eviction {
  using record = block<Bytes>;
  using entry = eviction_slot<record>;
#if defined(__AVX512F__)
  static constexpr std::size_t indirect_threshold = 512;
#else
  static constexpr std::size_t indirect_threshold = 1024;
#endif
  using placement_type = std::conditional_t<(Bytes >= indirect_threshold), indirect_placement, placement>;

public:
  explicit eviction(const geometry& g) :
      storage_(g.scheduled_path_slots() + g.stash_size + g.round_size),
      marks_(g.round_size),
      prefix_(g.round_size + 1),
      placement_(g) {}

  bool evict(
      const geometry& g, subtree<Bytes>& tree, std::size_t index, std::size_t round,
      std::span<const record> writebacks
  ) {
    const auto suffix = g.scheduled_suffix(round);
    auto slots = std::span(storage_).first(g.eviction_slots());
    auto paths = slots.first(g.scheduled_path_slots());
    auto stash = slots.subspan(paths.size(), g.stash_size);

    tree.read_paths(g, suffix, paths);
    tree.read_stash(stash);
    const bool routed = collect_incoming(g, index, writebacks);
    const bool fits = placement_.pack(g, suffix, slots);

    tree.write_paths(g, suffix, paths);
    tree.write_stash(slots.subspan(g.packed_stash_offset(), g.stash_size));
    return routed & fits;
  }

private:
  bool collect_incoming(const geometry& g, std::size_t index, std::span<const record> writebacks) {
    auto incoming = std::span(storage_).last(g.round_size);
    for (std::size_t i = 0; i < writebacks.size(); ++i) {
      incoming[i].block = writebacks[i];
    }
    if (g.subtrees == 1) {
      return true;
    }
    for (std::size_t i = 0; i < incoming.size(); ++i) {
      auto& pos = incoming[i].block.position;
      const auto here = obliv::ct_eq(g.subtree(pos.leaf), index);
      obliv::ct_set(&pos.address, dummy_address, !here);
      marks_[i] = pos.address != dummy_address;
    }
    sortshuffle::ser::orshuffle::orcompact(incoming.data(), incoming.size(), marks_.data(), prefix_.data());
    return prefix_.back() <= g.incoming_capacity;
  }

  std::vector<entry> storage_;
  std::vector<std::uint8_t> marks_;
  std::vector<std::uint32_t> prefix_;
  placement_type placement_;
};

} // namespace sn::oram::sonicpp::detail

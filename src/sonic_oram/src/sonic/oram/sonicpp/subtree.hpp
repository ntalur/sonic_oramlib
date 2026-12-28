#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "sonic/oram/sonicpp/block.hpp"
#include "sonic/oram/sonicpp/geometry.hpp"

namespace sn::oram::sonicpp::detail {

template <std::size_t Bytes> class subtree {
  using value = typename block<Bytes>::value;
  using slot = eviction_slot<block<Bytes>>;

  struct alignas(Bytes % 64 == 0 ? 64 : 8) stored_value {
    value bytes;
  };

public:
  explicit subtree(const geometry& g) :
      upper_copies_begin_((2 * g.subtree_leaves() - g.paths_per_subtree) * g.bucket_size),
      stash_begin_(upper_copies_begin_ + g.paths_per_subtree * g.upper_slots_per_path()),
      positions_(stash_begin_ + g.stash_size),
      values_(positions_.size()) {}

  value read_and_remove(const geometry& g, std::uint32_t leaf, std::uint64_t key) {
    value result{};

    auto read = [&](std::size_t i) {
      auto& address = positions_[i].address;
      const bool match = address == key;
      obliv::ct_set(&address, dummy_address, match);
      obliv::ct_set_array(result.data(), values_[i].bytes.data(), Bytes, match);
    };

    visit_path(g, leaf, read);
    for (auto i = stash_begin_; i < positions_.size(); ++i) {
      read(i);
    }
    return result;
  }

  void read_paths(const geometry& g, std::size_t suffix, std::span<slot> paths) const {
    std::size_t next = 0;
    visit_scheduled_paths(g, suffix, [&](std::size_t i) { load(i, paths[next++]); });
  }

  void write_paths(const geometry& g, std::size_t suffix, std::span<const slot> paths) {
    std::size_t next = 0;
    visit_scheduled_paths(g, suffix, [&](std::size_t i) { store(i, paths[next++]); });
  }

  void read_stash(std::span<slot> stash) const {
    for (std::size_t i = 0; i < stash.size(); ++i) {
      load(stash_begin_ + i, stash[i]);
    }
  }

  void write_stash(std::span<const slot> stash) {
    for (std::size_t i = 0; i < stash.size(); ++i) {
      store(stash_begin_ + i, stash[i]);
    }
  }

private:
  [[gnu::always_inline]] void visit_scheduled_paths(const geometry& g, std::size_t suffix, const auto& visit) const {
    for (std::size_t prefix = 0; prefix < g.paths_per_subtree; ++prefix) {
      const auto leaf = (prefix << g.suffix_bits()) | suffix;
      visit_path(g, leaf, visit);
    }
  }

  [[gnu::always_inline]] void visit_path(const geometry& g, std::size_t leaf, const auto& visit) const {
    const auto leaf_node = g.subtree_leaves() + g.local_leaf(leaf);
    const auto first_lower_node = g.paths_per_subtree;

    for (auto node = leaf_node; node >= first_lower_node; node /= 2) {
      const auto bucket = (node - first_lower_node) * g.bucket_size;
      for (std::size_t i = 0; i < g.bucket_size; ++i) {
        visit(bucket + i);
      }
    }

    const auto copied_slots = g.upper_slots_per_path();
    const auto upper_copy = upper_copies_begin_ + g.path_prefix(leaf) * copied_slots;
    for (std::size_t i = 0; i < copied_slots; ++i) {
      visit(upper_copy + i);
    }
  }

  void load(std::size_t i, slot& out) const {
    out.block.position = positions_[i];
    out.block.data = values_[i].bytes;
  }

  void store(std::size_t i, const slot& in) {
    positions_[i] = in.block.position;
    values_[i].bytes = in.block.data;
  }

  std::size_t upper_copies_begin_;
  std::size_t stash_begin_;
  std::vector<location> positions_;
  std::vector<stored_value> values_;
};

} // namespace sn::oram::sonicpp::detail

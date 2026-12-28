#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "sonic/oram/zingoram/analysis.hpp"

namespace sn::oram::sonicpp {

struct options {
  std::size_t block_count;
  std::size_t max_batch_size = 1;
  std::size_t bucket_size = 8;
  std::size_t eviction_rate = 8;
  std::size_t subtrees = 1;
  std::size_t paths_per_subtree = 1;
  unsigned overflow_bits = zingoram::analysis::overflow_bits;
};

struct geometry {
  std::size_t subtrees;
  std::size_t bucket_size;
  std::size_t paths_per_subtree;
  std::size_t leaf_count;
  unsigned subtree_height;
  unsigned overlap_depth;
  std::size_t round_size;
  std::size_t incoming_capacity;
  std::size_t stash_size;

  std::size_t subtree_leaves() const { return std::size_t{1} << subtree_height; }
  std::size_t subtree(std::size_t leaf) const { return (leaf & (leaf_count - 1)) >> subtree_height; }
  std::size_t local_leaf(std::size_t leaf) const { return leaf & (subtree_leaves() - 1); }

  unsigned suffix_bits() const { return subtree_height - overlap_depth; }
  std::size_t path_prefix(std::size_t leaf) const { return local_leaf(leaf) >> suffix_bits(); }
  std::size_t leaf_suffix(std::size_t leaf) const { return leaf & ((std::size_t{1} << suffix_bits()) - 1); }

  std::size_t scheduled_suffix(std::size_t round) const {
    return suffix_bits() == 0 ? 0 : __builtin_bitreverse64(round) >> (64 - suffix_bits());
  }

  std::size_t upper_slots_per_path() const { return overlap_depth * bucket_size; }
  std::size_t slots_per_path() const { return (subtree_height + 1) * bucket_size; }
  std::size_t scheduled_path_slots() const { return paths_per_subtree * slots_per_path(); }
  std::size_t eviction_slots() const { return scheduled_path_slots() + stash_size + incoming_capacity; }

  std::size_t packed_stash_offset() const {
    return paths_per_subtree == 1 ? scheduled_path_slots() : eviction_slots() - stash_size;
  }
};

inline geometry make_geometry(const options& opt) {
  namespace analysis = zingoram::analysis;
  if (opt.block_count == 0 || opt.block_count > UINT32_MAX || opt.max_batch_size == 0 ||
      opt.max_batch_size > UINT32_MAX) {
    throw std::invalid_argument("block count and maximum batch size must be positive 32-bit counts");
  }
  if (!std::has_single_bit(opt.subtrees) || !std::has_single_bit(opt.paths_per_subtree) ||
      opt.subtrees > UINT32_MAX / opt.paths_per_subtree) {
    throw std::invalid_argument("subtree and path counts must be powers of two with a 32-bit product");
  }
  if (opt.bucket_size < 3 || opt.bucket_size > UINT32_MAX || opt.eviction_rate == 0 || opt.eviction_rate > UINT32_MAX ||
      opt.eviction_rate > analysis::max_eviction_rate(opt.bucket_size)) {
    throw std::invalid_argument("invalid bucket size or eviction rate");
  }
  if (opt.overflow_bits == 0 || opt.overflow_bits > 128) {
    throw std::invalid_argument("overflow_bits must be between 1 and 128");
  }

  const auto paths = opt.subtrees * opt.paths_per_subtree;
  const auto round_size = paths * opt.eviction_rate;
  const auto height = analysis::zingoram_tree_height(opt.block_count, opt.eviction_rate);
  const auto leaves = std::max(paths, std::size_t{1} << height);
  if (round_size > UINT32_MAX || leaves - 1 > UINT32_MAX) {
    throw std::invalid_argument("round size or leaf index exceeds 32 bits");
  }

  const auto routing_depth = std::countr_zero(opt.subtrees);
  const auto excess = analysis::stash_bound(opt.bucket_size, opt.eviction_rate, opt.overflow_bits);
  const geometry shape{
      .subtrees = opt.subtrees,
      .bucket_size = opt.bucket_size,
      .paths_per_subtree = opt.paths_per_subtree,
      .leaf_count = leaves,
      .subtree_height = static_cast<unsigned>(std::countr_zero(leaves) - routing_depth),
      .overlap_depth = static_cast<unsigned>(std::countr_zero(opt.paths_per_subtree)),
      .round_size = round_size,
      .incoming_capacity = analysis::balls_and_bins_integer(round_size, opt.subtrees, opt.overflow_bits),
      .stash_size = routing_depth * opt.bucket_size + excess,
  };
  if (shape.eviction_slots() > UINT32_MAX / 4) {
    throw std::invalid_argument("too many slots per eviction");
  }
  return shape;
}

} // namespace sn::oram::sonicpp

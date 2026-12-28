#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <numeric>
#include <span>
#include <stdexcept>
#include <vector>

#include "sonic/obliv/types/choice.hpp"
#include "sonic/oram/sonicpp/eviction.hpp"
#include "sonic/threads/thread_team.hpp"

namespace sn::oram::sonicpp {

struct request {
  location current;
  location next;
  bool is_write = false;
};

template <std::size_t Bytes> class client {
  using block = detail::block<Bytes>;
  using subtree = detail::subtree<Bytes>;

public:
  using value = typename block::value;

  client(const options& opt, threads::thread_team team) :
      shape_(make_geometry(opt)),
      team_(team.limited_to(std::min(shape_.subtrees, team.logical_threads()))),
      subtree_offsets_(shape_.subtrees + 1),
      request_order_(opt.max_batch_size),
      pending_(opt.max_batch_size + shape_.round_size),
      failed_(shape_.subtrees) {
    trees_.reserve(shape_.subtrees);
    for (std::size_t i = 0; i < shape_.subtrees; ++i) {
      trees_.emplace_back(shape_);
    }

    evictions_.reserve(team_.logical_threads());
    for (std::size_t i = 0; i < team_.logical_threads(); ++i) {
      evictions_.emplace_back(shape_);
    }
  }

  const geometry& shape() const { return shape_; }

  void access_batch(std::span<const request> requests, std::span<value> values) {
    if (requests.size() != values.size() || requests.size() > request_order_.size()) {
      throw std::invalid_argument("invalid SONIC++ batch size");
    }
    if (requests.empty()) {
      return;
    }

    auto writebacks = std::span(pending_).subspan(pending_count_, requests.size());
    read_batch(requests, values, writebacks);
    remove_old_copies(requests);

    pending_count_ += writebacks.size();
    evict_full_rounds();
  }

  void flush() {
    if (pending_count_ == 0) {
      return;
    }

    std::fill(pending_.begin() + pending_count_, pending_.begin() + shape_.round_size, block{});
    pending_count_ = shape_.round_size;
    evict_full_rounds();
  }

private:
  [[gnu::always_inline]]
  void read_batch(std::span<const request> requests, std::span<value> values, std::span<block> writebacks) {
    if (trees_.size() == 1) {
      for (std::size_t i = 0; i < requests.size(); ++i) {
        access_one(trees_.front(), requests[i], values[i], writebacks[i]);
      }
      return;
    }

    group_by_subtree(requests);
    team_.parallel_for<std::size_t>(0, trees_.size(), [&](std::size_t t) noexcept {
      for (auto j = subtree_offsets_[t]; j < subtree_offsets_[t + 1]; ++j) {
        const auto i = request_order_[j];
        access_one(trees_[t], requests[i], values[i], writebacks[i]);
      }
    });
  }

  void group_by_subtree(std::span<const request> requests) {
    std::fill(subtree_offsets_.begin(), subtree_offsets_.end(), 0);
    for (const auto& req : requests) {
      ++subtree_offsets_[shape_.subtree(req.current.leaf)];
    }
    std::partial_sum(subtree_offsets_.begin(), subtree_offsets_.end(), subtree_offsets_.begin());

    for (auto i = requests.size(); i-- > 0;) {
      const auto t = shape_.subtree(requests[i].current.leaf);
      request_order_[--subtree_offsets_[t]] = i;
    }
  }

  void access_one(subtree& tree, const request& req, value& data, block& writeback) const {
    const auto key = req.current.lookup_key();
    auto previous = tree.read_and_remove(shape_, req.current.leaf, key);

    for (const auto& slot : std::span(pending_).first(pending_count_)) {
      const bool match = slot.position.address == key;
      obliv::ct_set_array(previous.data(), slot.data.data(), Bytes, match);
    }

    writeback.position = req.next;
    obliv::ct_select_array(writeback.data.data(), data.data(), previous.data(), Bytes, req.is_write);
    data = previous;
  }

  void remove_old_copies(std::span<const request> requests) {
    for (auto& slot : std::span(pending_).first(pending_count_)) {
      auto& address = slot.position.address;
      obliv::choice accessed;
      for (const auto& req : requests) {
        accessed = accessed || obliv::choice(obliv::ct_eq(address, req.current.address));
      }
      obliv::ct_set(&address, dummy_address, accessed.unwrap());
    }
  }

  void evict_full_rounds() {
    const auto round_size = shape_.round_size;
    if (pending_count_ < round_size) {
      return;
    }

    const auto rounds = pending_count_ / round_size;
    const auto writebacks = std::span<const block>(pending_).first(rounds * round_size);
    team_.parallel_for<std::size_t>(0, trees_.size(), [&](std::size_t t, std::size_t worker) noexcept {
      auto& eviction = evictions_[worker];
      bool success = true;
      for (std::size_t i = 0; i < rounds; ++i) {
        const auto round = writebacks.subspan(i * round_size, round_size);
        success &= eviction.evict(shape_, trees_[t], t, next_round_ + i, round);
      }
      failed_[t] = !success;
    });

    if (std::accumulate(failed_.begin(), failed_.end(), 0u) != 0) {
      std::terminate();
    }

    next_round_ += rounds;
    pending_count_ -= writebacks.size();
    std::copy_n(pending_.begin() + writebacks.size(), pending_count_, pending_.begin());
  }

  geometry shape_;
  threads::thread_team team_;
  std::vector<subtree> trees_;
  std::vector<detail::eviction<Bytes>> evictions_;

  std::vector<std::size_t> subtree_offsets_;
  std::vector<std::uint32_t> request_order_;
  std::vector<block> pending_;
  std::vector<std::uint8_t> failed_;
  std::size_t pending_count_ = 0;
  std::size_t next_round_ = 0;
};

} // namespace sn::oram::sonicpp

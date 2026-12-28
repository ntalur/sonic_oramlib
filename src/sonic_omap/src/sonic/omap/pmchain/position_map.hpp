#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <vector>

#include "sonic/obliv/ops/core_ops.hpp"
#include "sonic/obliv/types/choice.hpp"
#include "sonic/sortshuffle/par/bitonic.hpp"
#include "sonic/threads/thread_team.hpp"
#include "sonic/util/span.hpp"

namespace sn::omap::pmchain {

struct position {
  std::uint32_t address;
  std::uint32_t counter;
};

template <class Table> class position_map {
  using entry = typename Table::template maybe_dummy<typename Table::op_request>;
  using query = typename Table::data_query;
  static_assert(Table::block_size >= sizeof(position));

public:
  struct operation {
    typename Table::key_type key{};
    bool is_write = false;
    bool is_dummy = false;
    std::uint32_t extra_data = 0;
  };

  position_map(std::size_t block_count, std::size_t batch_size) :
      counters_(block_count),
      first_buckets_(block_count),
      second_buckets_(block_count),
      requests_(batch_size),
      results_(2 * batch_size),
      marks_(results_.size()),
      prefix_(results_.size() + 1) {}

  void initialize(Table& table) {
    table.initialize();
    for (std::size_t i = 0; i < counters_.size(); ++i) {
      const position initial{static_cast<std::uint32_t>(i), 0};
      auto& row = counters_[i];
      row.key = initial.address;
      row.flags = static_cast<std::uint8_t>(query::flag::query_read);
      std::memcpy(row.data.data(), &initial, sizeof(initial));
    }
  }

  void set_request(std::size_t i, const operation& op) {
    auto& request = requests_[i];
    request.is_dummy = op.is_dummy;
    request.value.key = op.key;
    request.value.is_write = op.is_write;
    request.value.extra_data = op.extra_data;
  }

  void advance(Table& table) {
    table.build(requests_);
    table.access_batch(counters_, first_buckets_, second_buckets_, increment);
    table.retrieve(results_, marks_, prefix_);

    std::size_t expected = 0;
    for (const auto& request : requests_) {
      expected += !request.is_dummy;
    }
    if (prefix_.back() != expected) {
      std::terminate();
    }
  }

  void restore_order(threads::thread_team& team) {
    auto order = [](const entry& item) { return (std::uint64_t{item.is_dummy} << 32) | item.value.extra_data; };
    sortshuffle::par::bitonic_sort(results_.data(), requests_.size(), team, order);
  }

  sn::util::span<entry> results() { return {results_.data(), requests_.size()}; }
  sn::util::span<const entry> results() const { return {results_.data(), requests_.size()}; }

  position previous(std::size_t i) const {
    position result;
    std::memcpy(&result, results_[i].value.data.data(), sizeof(result));
    return result;
  }

private:
  static constexpr auto increment = [](std::uint8_t* row, std::uint8_t* request, obliv::choice match) {
    position current;
    std::memcpy(&current, row, sizeof(current));
    std::uint64_t previous;
    std::memcpy(&previous, request, sizeof(previous));
    obliv::ct_set(&previous, std::bit_cast<std::uint64_t>(current), match.unwrap());
    std::memcpy(request, &previous, sizeof(previous));

    current.counter += match.unwrap();
    std::memcpy(row, &current, sizeof(current));
  };

  std::vector<query> counters_;
  std::vector<typename Table::bucket_index> first_buckets_, second_buckets_;
  std::vector<entry> requests_, results_;
  std::vector<std::uint8_t> marks_;
  std::vector<std::size_t> prefix_;
};

} // namespace sn::omap::pmchain

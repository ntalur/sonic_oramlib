#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

#include "sonic/crypto/buffered_prng.hpp"
#include "sonic/crypto/prf.hpp"
#include "sonic/omap/o2th/client.hpp"
#include "sonic/omap/pmchain/position_map.hpp"
#include "sonic/oram/adapter/helpers.hpp"
#include "sonic/oram/sonicpp/client.hpp"

namespace sn::omap::pmchain {

template <std::size_t Bytes> class sonicpp_array {
  using tree = oram::sonicpp::client<Bytes>;
  using table = o2th::o2th_rwkv<std::uint32_t, 8>;
  using options = oram::sonicpp::options;

public:
  using value = typename tree::value;

  struct operation {
    std::uint32_t address;
    bool is_write = false;
  };

  sonicpp_array(const options& opt, std::span<const value> initial, threads::thread_pool& pool) :
      team_(pool),
      table_(table_config(opt, initial.size()), threads::thread_team(pool)),
      positions_(initial.size(), opt.max_batch_size),
      tree_(opt, threads::thread_team(pool)),
      requests_(opt.max_batch_size),
      prfs_(team_.logical_threads()) {
    positions_.initialize(table_);
    crypto::buffered_prng<> random;
    const auto key = crypto::prf::generate_key(random.engine());
    for (auto& prf : prfs_) {
      prf.set_key(key);
    }
    populate(initial, random);
  }

  const auto& shape() const { return tree_.shape(); }

  void access_batch(std::span<const operation> ops, std::span<value> values) {
    if (ops.size() != requests_.size() || values.size() != ops.size()) {
      throw std::invalid_argument("PMCHAIN requires a full batch");
    }
    if (batches_ == UINT32_MAX) {
      throw std::length_error("PMCHAIN counter limit reached");
    }
    ++batches_;
    for (std::uint32_t i = 0; i < ops.size(); ++i) {
      positions_.set_request(i, {.key = ops[i].address, .extra_data = i});
    }
    positions_.advance(table_);
    positions_.restore_order(team_);

    team_.parallel_for<std::size_t>(0, ops.size(), [&](std::size_t i, std::size_t worker) noexcept {
      const auto [id, counter] = positions_.previous(i);
      auto& prf = prfs_[worker];
      requests_[i] = {
          .current = {id, leaf(prf, id, counter)},
          .next = {id, leaf(prf, id, counter + 1)},
          .is_write = ops[i].is_write,
      };
    });
    tree_.access_batch(requests_, values);
  }

  void flush() { tree_.flush(); }

private:
  static table::config table_config(const options& opt, std::size_t size) {
    if (size != opt.block_count || opt.max_batch_size == 0 || opt.max_batch_size > size || size > UINT32_MAX) {
      throw std::invalid_argument("invalid array size or batch size");
    }
    const auto bucket_size = std::min<std::size_t>(64, opt.max_batch_size);
    if (opt.max_batch_size % bucket_size != 0) {
      throw std::invalid_argument("PMCHAIN batches above 64 must be multiples of 64");
    }
    return {.block_count = opt.max_batch_size, .bucket_size = bucket_size};
  }

  std::uint32_t leaf(crypto::prf& prf, std::uint32_t address, std::uint32_t counter) const {
    return oram::adapter::detail::derive_leaf(prf, shape().leaf_count, address, counter);
  }

  void populate(std::span<const value> initial, crypto::buffered_prng<>& random) {
    std::vector<value> data(requests_.size());
    for (std::size_t first = 0; first < initial.size(); first += requests_.size()) {
      const auto count = std::min(requests_.size(), initial.size() - first);
      for (std::size_t i = 0; i < count; ++i) {
        const auto id = static_cast<std::uint32_t>(first + i);
        const auto path = static_cast<std::uint32_t>(random.random_u64() & (shape().leaf_count - 1));
        requests_[i] = {{oram::sonicpp::dummy_address, path}, {id, leaf(prfs_.front(), id, 0)}, true};
        data[i] = initial[id];
      }
      tree_.access_batch(std::span(requests_).first(count), std::span(data).first(count));
    }
    tree_.flush();
  }

  threads::thread_team team_;
  table table_;
  position_map<table> positions_;
  tree tree_;
  std::vector<oram::sonicpp::request> requests_;
  std::vector<crypto::prf> prfs_;
  std::uint32_t batches_ = 0;
};

} // namespace sn::omap::pmchain

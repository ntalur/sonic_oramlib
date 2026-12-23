#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "sonic/crypto/buffered_prng.hpp"
#include "sonic/omap/lbrouter/types.hpp"
#include "sonic/threads/thread_team.hpp"
#include "sonic/util/log.hpp"
#include "sonic/util/span.hpp"

namespace sn::omap::lbrouter {

template <typename Key, std::size_t PayloadBytes> struct state {
  using types = router_types<Key, PayloadBytes>;
  using key_type = typename types::key_type;
  using config = typename types::config;
  using derived_config = typename types::derived_config;
  using request = typename types::request;
  using routed_slot = typename types::routed_slot;
  template <typename T> using maybe_dummy = typename types::template maybe_dummy<T>;

  state(config cfg_in, sn::threads::thread_team workers_in, sn::util::log::logger log_in) :
      cfg(cfg_in), workers(std::move(workers_in)), log(std::move(log_in)) {}

  [[nodiscard]] sn::util::span<routed_slot> routing_span() noexcept {
#if defined(ORAM_DEBUG)
    sn::util::log::ensure(derived.output_slots > 0, "lbrouter::state: derived configuration not initialized");
#endif
    return sn::util::span<routed_slot>(routing_slots.data(), derived.output_slots);
  }

  [[nodiscard]] sn::util::span<routed_slot> bin_span(std::size_t bin_index) noexcept {
#if defined(ORAM_DEBUG)
    sn::util::log::ensure(derived.bin_capacity > 0, "lbrouter::state: derived configuration not initialized");
    sn::util::log::ensure(bin_index < cfg.suboram_count, "lbrouter::state: bin index out of range");
#endif
    const std::size_t offset = bin_index * derived.bin_capacity;
    return sn::util::span<routed_slot>(
        routing_slots.data() + static_cast<std::ptrdiff_t>(offset), derived.bin_capacity
    );
  }

  config cfg{};
  derived_config derived{};
  sn::threads::thread_team workers;
  sn::util::log::logger log;

  sn::crypto::buffered_prng<> rng{};

  std::vector<routed_slot> routing_slots{};
  std::vector<std::uint8_t> compact_marks{};
  std::vector<std::size_t> compact_prefix{};

  std::size_t routed_count = 0;
  std::size_t dropped_count = 0;
  std::size_t reassembled_count = 0;

  bool pending_route = false;
  bool ready_bins = false;
};

}

#pragma once

#include <utility>

#include "sonic/omap/lbrouter/helpers.hpp"
#include "sonic/omap/lbrouter/route.hpp"
#include "sonic/omap/lbrouter/reassemble.hpp"
#include "sonic/omap/lbrouter/state.hpp"
#include "sonic/util/log.hpp"

namespace sn::omap::lbrouter {

template <typename Key, std::size_t PayloadBytes> class lbrouter {
public:
  using types = router_types<Key, PayloadBytes>;
  using state_type = state<Key, PayloadBytes>;
  using config = typename types::config;
  using request = typename types::request;
  template <typename T> using maybe_dummy = typename types::template maybe_dummy<T>;
  using routed_slot = typename types::routed_slot;

  lbrouter(
      config cfg, sn::threads::thread_team workers, sn::util::log::logger log = sn::util::log::create("lbrouter")
  ) :
      state_(cfg, std::move(workers), std::move(log)) {}

  void initialize() { ::sn::omap::lbrouter::initialize(state_); }

  void ingest_batch(sn::util::span<const maybe_dummy<request>> requests) {
    ::sn::omap::lbrouter::ingest_batch(state_, requests);
  }

  void route() { ::sn::omap::lbrouter::route(state_); }

  void reassemble(sn::util::span<const maybe_dummy<request>> requests, sn::util::span<maybe_dummy<request>> outputs) {
    ::sn::omap::lbrouter::reassemble(state_, requests, outputs);
  }

  [[nodiscard]] sn::util::span<routed_slot> bin_view(std::size_t suboram_index) {
    return ::sn::omap::lbrouter::bin_view(state_, suboram_index);
  }

  [[nodiscard]] routing_stats stats() const noexcept { return ::sn::omap::lbrouter::stats(state_); }

  [[nodiscard]] state_type& state_ref() noexcept { return state_; }

private:
  state_type state_;
};

}

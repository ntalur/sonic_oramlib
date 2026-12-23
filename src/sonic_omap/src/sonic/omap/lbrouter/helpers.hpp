#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

#include "sonic/omap/lbrouter/state.hpp"
#include "sonic/oram/zingoram/analysis.hpp"
#include "sonic/util/log.hpp"
#include "sonic/util/profiling.hpp"

namespace sn::omap::lbrouter {

template <typename Key, std::size_t PayloadBytes>
[[nodiscard]] inline typename router_types<Key, PayloadBytes>::derived_config compute_derived_config(
    const typename router_types<Key, PayloadBytes>::config& cfg
) {
  sn::util::log::ensure(cfg.batch_size > 0, "lbrouter: batch_size must be positive");
  sn::util::log::ensure(cfg.suboram_count > 0, "lbrouter: suboram_count must be positive");
  sn::util::log::ensure(cfg.security_parameter_lambda > 0.0, "lbrouter: lambda must be positive");

  using derived_config = typename router_types<Key, PayloadBytes>::derived_config;
  derived_config derived{};

  const std::uint64_t capacity = sn::oram::zingoram::analysis::balls_and_bins_integer(
      static_cast<std::uint64_t>(cfg.batch_size), static_cast<std::uint64_t>(cfg.suboram_count),
      cfg.security_parameter_lambda
  );
  sn::util::log::ensure(capacity > 0, "lbrouter: bin capacity calculation returned zero");

  derived.bin_capacity = static_cast<std::size_t>(capacity);
  constexpr std::size_t max_size = std::numeric_limits<std::size_t>::max();
  sn::util::log::ensure(
      cfg.suboram_count <= max_size / derived.bin_capacity, "lbrouter: output size exceeds addressable range"
  );
  sn::util::log::ensure(cfg.suboram_count <= 256, "lbrouter: suboram_count exceeds supported routing limit (256)");

  derived.output_slots = cfg.suboram_count * derived.bin_capacity;
  derived.filler_offset = cfg.batch_size;
  sn::util::log::ensure(
      derived.output_slots <= max_size - cfg.batch_size, "lbrouter: routing buffer size exceeds addressable range"
  );
  derived.routing_capacity = cfg.batch_size + derived.output_slots;
  return derived;
}

template <typename Key, std::size_t PayloadBytes>
inline void reset_routing_slots(state<Key, PayloadBytes>& st) noexcept {
  sn_prof_zone("lbrouter.reset_routing_slots");
  for (auto& slot : st.routing_slots) {
    slot.item.key = st.cfg.invalid_key;
    slot.item.suboram_index = 0;
    slot.item.is_write = false;
    slot.item.payload.fill(0);
    slot.source_index = 0;
    slot.is_dummy = true;
    slot.io_tag = 0;
  }
}

template <typename Key, std::size_t PayloadBytes> inline void initialize(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.initialize");
  st.derived = compute_derived_config<Key, PayloadBytes>(st.cfg);

  st.routing_slots.assign(st.derived.routing_capacity, typename state<Key, PayloadBytes>::routed_slot{});
  st.compact_marks.assign(st.derived.routing_capacity, 0);
  st.compact_prefix.assign(st.derived.routing_capacity + 1, 0);

  reset_routing_slots(st);

  st.routed_count = 0;
  st.dropped_count = 0;
  st.reassembled_count = 0;
  st.pending_route = false;
  st.ready_bins = false;

  st.log.inff(
      "lbrouter.initialize: batch_size=%zu suborams=%zu payload=%zu bin_capacity=%zu output_slots=%zu lambda=%.2f",
      st.cfg.batch_size, st.cfg.suboram_count, router_types<Key, PayloadBytes>::payload_bytes, st.derived.bin_capacity,
      st.derived.output_slots, st.cfg.security_parameter_lambda
  );
}

}

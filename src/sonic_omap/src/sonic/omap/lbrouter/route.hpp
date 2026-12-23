#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "sonic/obliv/ops/core_ops.hpp"
#include "sonic/obliv/ops/platform_ops.hpp"
#include "sonic/obliv/ops/word_ops.hpp"
#include "sonic/obliv/types/choice.hpp"
#include "sonic/omap/lbrouter/helpers.hpp"
#include "sonic/sortshuffle/par/bitonic.hpp"
#include "sonic/sortshuffle/ser/orshuffle.hpp"
#include "sonic/util/log.hpp"
#include "sonic/util/profiling.hpp"
#include "sonic/util/span.hpp"

namespace sn::omap::lbrouter {

namespace detail {

template <typename Key> struct routing_sort_key {
  using word_type = std::uint64_t;
  word_type high = 0;
  word_type low = 0;
};

template <typename Key, std::size_t PayloadBytes>
inline routing_sort_key<Key> make_sort_key(const typename state<Key, PayloadBytes>::routed_slot& slot) noexcept {
  routing_sort_key<Key> key{};
  using unsigned_key = std::make_unsigned_t<Key>;

  const std::uint8_t bin = static_cast<std::uint8_t>(slot.item.suboram_index);
  const unsigned_key raw_key = static_cast<unsigned_key>(slot.item.key);
  const std::uint64_t dummy_bit = slot.is_dummy ? 1ULL : 0ULL;

  const std::uint64_t bin_field = static_cast<std::uint64_t>(bin) << 56U;
  const std::uint64_t key_field_high = static_cast<std::uint64_t>(raw_key >> 8);
  const std::uint64_t key_field_low = (static_cast<std::uint64_t>(raw_key & 0xFFULL) << 1U) | dummy_bit;

  key.high = bin_field | key_field_high;
  key.low = key_field_low;
  return key;
}

template <typename Key> struct routing_key_compare {
  bool operator()(const routing_sort_key<Key>& lhs, const routing_sort_key<Key>& rhs) const noexcept {
    sn::obliv::choice high_lt(sn::obliv::ct_lt(lhs.high, rhs.high));
    sn::obliv::choice high_eq(sn::obliv::ct_eq(lhs.high, rhs.high));
    sn::obliv::choice low_lt(sn::obliv::ct_lt(lhs.low, rhs.low));
    sn::obliv::choice result = high_lt || (high_eq && low_lt);
    return result.unwrap();
  }
};

template <typename Key, std::size_t PayloadBytes> inline void populate_fillers(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.populate_fillers");
  std::size_t cursor = st.derived.filler_offset;
  for (std::size_t bin = 0; bin < st.cfg.suboram_count; ++bin) {
    for (std::size_t slot = 0; slot < st.derived.bin_capacity; ++slot) {
      auto& entry = st.routing_slots[cursor++];
      entry.item.key = st.cfg.invalid_key;
      entry.item.payload.fill(0);
      entry.item.suboram_index = static_cast<std::uint32_t>(bin);
      entry.item.is_write = false;
      entry.source_index = std::numeric_limits<std::uint32_t>::max();
      entry.is_dummy = true;
      entry.io_tag = k_slot_tag_response;
    }
  }
}

template <typename Key, std::size_t PayloadBytes> inline void sort_routing_buffer(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.sort");
  auto extractor = [](const typename state<Key, PayloadBytes>::routed_slot& slot) noexcept {
    return make_sort_key<Key, PayloadBytes>(slot);
  };
  routing_key_compare<Key> comparator{};
  sn::sortshuffle::par::bitonic_sort<typename state<Key, PayloadBytes>::routed_slot>(
      st.routing_slots.data(), st.routing_slots.size(), st.workers, extractor, comparator
  );
}

template <typename Key, std::size_t PayloadBytes> inline void select_bin_capacity(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.select");
  const std::size_t total = st.routing_slots.size();
  const std::size_t bin_capacity = st.derived.bin_capacity;

  std::uint8_t active_bin = 0;
  typename router_types<Key, PayloadBytes>::key_type prev_key = st.cfg.invalid_key;
  std::uint8_t prev_valid = 0;
  std::size_t bin_fill = 0;
  [[maybe_unused]] std::size_t kept_total = 0;

  for (std::size_t ix = 0; ix < total; ++ix) {
    auto& slot = st.routing_slots[ix];
    const std::uint8_t bin = static_cast<std::uint8_t>(slot.item.suboram_index);

    sn::obliv::choice same_bin(sn::obliv::ct_eq(bin, active_bin));
    sn::obliv::choice new_bin = !same_bin;
    active_bin = sn::obliv::ct_select<std::uint8_t>(bin, active_bin, new_bin.unwrap());
    bin_fill = sn::obliv::ct_select<std::size_t>(0, bin_fill, new_bin.unwrap());
    prev_key = sn::obliv::ct_select<typename router_types<Key, PayloadBytes>::key_type>(
        st.cfg.invalid_key, prev_key, new_bin.unwrap()
    );
    prev_valid = sn::obliv::ct_select<std::uint8_t>(0U, prev_valid, new_bin.unwrap());

    const sn::obliv::choice real(!slot.is_dummy);
    sn::obliv::choice key_match(sn::obliv::ct_eq(slot.item.key, prev_key));
    sn::obliv::choice prev_ready = sn::obliv::choice(prev_valid != 0U);
    sn::obliv::choice duplicate = real && prev_ready && key_match && same_bin;

    const bool has_capacity = sn::obliv::ct_lt(bin_fill, bin_capacity);
    sn::obliv::choice keep_entry = sn::obliv::choice(has_capacity) && (!duplicate);
    bin_fill += sn::obliv::ct_select<std::size_t>(1U, 0U, keep_entry.unwrap());
    kept_total += sn::obliv::ct_select<std::size_t>(1U, 0U, keep_entry.unwrap());
    st.compact_marks[ix] = static_cast<std::uint8_t>(sn::obliv::ct_select<std::uint8_t>(1U, 0U, keep_entry.unwrap()));

    sn::obliv::choice update_prev = keep_entry && real;
    prev_key = sn::obliv::ct_select<typename router_types<Key, PayloadBytes>::key_type>(
        slot.item.key, prev_key, update_prev.unwrap()
    );
    prev_valid = sn::obliv::ct_select<std::uint8_t>(1U, prev_valid, update_prev.unwrap());

    sn::obliv::choice dropped_real = sn::obliv::choice(!has_capacity) && real && (!duplicate);
    st.dropped_count += sn::obliv::ct_select<std::size_t>(1U, 0U, dropped_real.unwrap());

#if defined(ORAM_DEBUG)
    if (st.log.verbosity() >= sn::util::log::level::pedantic) {
      st.log.pedf(
          "  select[%04zu]: bin=%u fill=%zu keep=%d dup=%d cap=%d dropped=%d key=%llu prev=%llu", ix,
          static_cast<unsigned>(active_bin), bin_fill, keep_entry.unwrap() ? 1 : 0, duplicate.unwrap() ? 1 : 0,
          has_capacity ? 1 : 0, dropped_real.unwrap() ? 1 : 0, static_cast<unsigned long long>(slot.item.key),
          static_cast<unsigned long long>(prev_key)
      );
    }
#endif
  }

#if defined(ORAM_DEBUG)
  sn::util::log::ensure(kept_total == st.derived.output_slots, "lbrouter: kept slot count mismatch");
#endif

  if (st.dropped_count > 0) {
    sn::util::log::failf("lbrouter: routing overflow, dropped %zu real items", st.dropped_count);
  }
}

template <typename Key, std::size_t PayloadBytes> inline void compact_selected(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.compact");
  sn::sortshuffle::ser::orshuffle::orcompact(
      st.routing_slots.data(), st.routing_slots.size(), st.compact_marks.data(), st.compact_prefix.data()
  );
}

#if defined(ORAM_DEBUG)
template <typename Key, std::size_t PayloadBytes> inline void debug_verify_bins(const state<Key, PayloadBytes>& st) {
  const std::size_t bin_capacity = st.derived.bin_capacity;
  for (std::size_t bin = 0; bin < st.cfg.suboram_count; ++bin) {
    typename router_types<Key, PayloadBytes>::key_type prev_key = st.cfg.invalid_key;
    bool prev_valid = false;
    for (std::size_t slot = 0; slot < bin_capacity; ++slot) {
      const std::size_t index = bin * bin_capacity + slot;
      const auto& entry = st.routing_slots[index];
      sn::util::log::ensure(
          entry.item.suboram_index == bin, "lbrouter: compaction reordered bin segments unexpectedly"
      );
      if (entry.is_dummy) {
        continue;
      }
      if (prev_valid) {
        sn::util::log::ensure(entry.item.key != prev_key, "lbrouter: duplicate key survived routing");
      }
      prev_key = entry.item.key;
      prev_valid = true;
    }
  }
}
#endif

}

template <typename Key, std::size_t PayloadBytes>
inline void ingest_batch(
    state<Key, PayloadBytes>& st,
    sn::util::span<
        const typename state<Key, PayloadBytes>::template maybe_dummy<typename state<Key, PayloadBytes>::request>>
        requests
) {
  sn_prof_zone("lbrouter.ingest_batch");
  sn::util::log::ensure(requests.size() == st.cfg.batch_size, "lbrouter.ingest_batch: size mismatch");

  typename state<Key, PayloadBytes>::request dummy{};
  dummy.key = st.cfg.invalid_key;
  dummy.payload.fill(0);
  dummy.suboram_index = 0;
  dummy.is_write = false;

  for (std::size_t ix = 0; ix < requests.size(); ++ix) {
    const auto& src = requests[ix];
#if defined(ORAM_DEBUG)
    if (!src.is_dummy) {
      sn::util::log::ensure(src.value.suboram_index < st.cfg.suboram_count, "lbrouter: suboram index out of range");
      sn::util::log::ensure(src.value.key != st.cfg.invalid_key, "lbrouter: invalid key is reserved for dummy");
    }
#endif

    auto& dst = st.routing_slots[ix];
    const sn::obliv::choice is_dummy(src.is_dummy);
    dst.item.suboram_index =
        sn::obliv::ct_select<std::uint32_t>(dummy.suboram_index, src.value.suboram_index, is_dummy.unwrap());
    dst.item.key = sn::obliv::ct_select<typename router_types<Key, PayloadBytes>::key_type>(
        dummy.key, src.value.key, is_dummy.unwrap()
    );
    sn::obliv::ct_select_words<PayloadBytes>(
        dst.item.payload.data(), dummy.payload.data(), src.value.payload.data(), is_dummy.unwrap()
    );
    const std::uint8_t selected_write = sn::obliv::ct_select<std::uint8_t>(
        static_cast<std::uint8_t>(dummy.is_write), static_cast<std::uint8_t>(src.value.is_write), is_dummy.unwrap()
    );
    dst.item.is_write = selected_write != 0U;
    dst.is_dummy = is_dummy.unwrap();
    dst.source_index = static_cast<std::uint32_t>(ix);
    dst.io_tag = k_slot_tag_response;
  }

  st.reassembled_count = 0;
  st.pending_route = true;
  st.ready_bins = false;
}

template <typename Key, std::size_t PayloadBytes> inline void route(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.route");
  sn::util::log::ensure(st.pending_route, "lbrouter.route: ingest batch before routing");

  st.routed_count = 0;
  st.dropped_count = 0;
  st.reassembled_count = 0;

  detail::populate_fillers(st);
  detail::sort_routing_buffer(st);
  detail::select_bin_capacity(st);
  detail::compact_selected(st);
#if defined(ORAM_DEBUG)
  detail::debug_verify_bins(st);
#endif

  st.pending_route = false;
  st.ready_bins = true;
}

template <typename Key, std::size_t PayloadBytes>
[[nodiscard]] inline sn::util::span<typename state<Key, PayloadBytes>::routed_slot> bin_view(
    state<Key, PayloadBytes>& st, std::size_t suboram_index
) {
  sn::util::log::ensure(st.ready_bins, "lbrouter.bin_view: route must complete before reading bins");
  return st.bin_span(suboram_index);
}

template <typename Key, std::size_t PayloadBytes>
[[nodiscard]] inline sn::util::span<const typename state<Key, PayloadBytes>::routed_slot> bin_view(
    const state<Key, PayloadBytes>& st, std::size_t suboram_index
) {
  sn::util::log::ensure(st.ready_bins, "lbrouter.bin_view: route must complete before reading bins");
  return st.bin_span(suboram_index);
}

struct routing_stats {
  std::size_t routed = 0;
  std::size_t dropped = 0;
  std::size_t reassembled = 0;
  std::size_t bin_capacity = 0;
};

template <typename Key, std::size_t PayloadBytes>
[[nodiscard]] inline routing_stats stats(const state<Key, PayloadBytes>& st) noexcept {
  routing_stats out{};
  out.routed = st.routed_count;
  out.dropped = st.dropped_count;
  out.reassembled = st.reassembled_count;
  out.bin_capacity = st.derived.bin_capacity;
  return out;
}

}

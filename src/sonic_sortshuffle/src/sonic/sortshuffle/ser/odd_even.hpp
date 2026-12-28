#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <span>

#include "sonic/sortshuffle/detail/util.hpp"

namespace sn::sortshuffle::ser {

template <class T> void odd_even_merge_sort(std::span<T> items) {
  constexpr std::size_t run_bytes = 16 * 1024;
  std::size_t run = 1;
  if (items.size_bytes() > run_bytes && items.size() > 1) {
    run = std::bit_floor(items.size() - 1);
    odd_even_merge_sort(items.first(run));
    odd_even_merge_sort(items.subspan(run));
  }

  const sortshuffle::detail::default_key<T> key;
  for (; run < items.size(); run *= 2) {
    for (auto stride = run; stride > 0; stride /= 2) {
      const auto first = stride == run ? 0 : stride;
      for (auto base = first; base + stride < items.size(); base += 2 * stride) {
        if (((base + stride) & (2 * run - 1)) == 0) {
          continue;
        }
        const auto count = std::min(stride, items.size() - base - stride);
        for (std::size_t i = base; i < base + count; ++i) {
          auto& left = items[i];
          auto& right = items[i + stride];
          sortshuffle::detail::swap_element(&left, &right, obliv::ct_gt(key(left), key(right)));
        }
      }
    }
  }
}

} // namespace sn::sortshuffle::ser

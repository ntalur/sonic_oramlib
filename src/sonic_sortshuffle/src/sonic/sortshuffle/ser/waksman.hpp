#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <stdexcept>
#include <vector>

#include "sonic/sortshuffle/detail/waksman_simd.hpp"

namespace sn::sortshuffle::ser {

class waksman {
  using wire = std::uint32_t;
  static constexpr auto padding = detail::waksman::wire_padding;

public:
  explicit waksman(std::size_t size) :
      pairs_(pair_capacity(size)),
      next_(size + padding),
      rank_(size + padding),
      next_rank_(size + padding),
      successor_(size + padding),
      goes_lower_(size + padding),
      order_(size + padding),
      output_switches_(size) {}

  template <class T, class Projection = std::identity>
  void permute(std::span<T> data, const auto& sources, Projection index_of = {}) {
    if (data.size() != sources.size() || data.size() != output_switches_.size()) {
      throw std::invalid_argument("permutation size mismatch");
    }

    auto order = std::span(order_).first(data.size());
    std::transform(sources.begin(), sources.end(), order.begin(), index_of);
    apply(data.data(), 1, order, output_switches_);
  }

private:
  template <class T>
  void apply(T* data, std::size_t stride, std::span<wire> sources, std::span<std::uint8_t> switches) {
    const auto n = sources.size();
    if (n < 2) {
      return;
    }
    if (n == 2) {
      detail::swap_element(data, data + stride, sources.front() != 0);
      return;
    }

    assign_halves(sources);
    for (std::size_t i = 0; i < (n - 1) / 2; ++i) {
      auto* first = data + 2 * i * stride;
      detail::swap_element(first, first + stride, goes_lower_[2 * i]);
    }

    auto output = switches.first(n / 2);
    auto inner = switches.subspan(n / 2);
    split_outputs(sources, output);

    const auto upper_size = (n + 1) / 2;
    apply(data, stride * 2, sources.first(upper_size), inner);
    apply(data + stride, stride * 2, sources.subspan(upper_size), inner);

    for (std::size_t i = 0; i < output.size(); ++i) {
      auto* first = data + 2 * i * stride;
      detail::swap_element(first, first + stride, output[i]);
    }
  }

  void assign_halves(std::span<const wire> sources) {
    const auto even_size = sources.size() + sources.size() % 2;
    pair_by_output(sources, even_size);
    find_cycle_minima(even_size);

    for (std::size_t i = 0; i < even_size; ++i) {
      goes_lower_[i] = rank_[i] > rank_[i ^ 1];
    }
  }

  void pair_by_output(std::span<const wire> sources, std::size_t even_size) {
    for (std::size_t i = 0; i < even_size; i += 2) {
      const wire first = sources[i];
      const wire second = i + 1 < sources.size() ? sources[i + 1] : i + 1;
      pairs_[i] = (std::uint64_t{first} << 32) | second;
      pairs_[i + 1] = (std::uint64_t{second} << 32) | first;
    }
    detail::waksman::sort_pairs(pairs_.data(), even_size);
  }

  void find_cycle_minima(std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
      const auto input_partner = i ^ 1;
      next_[i] = static_cast<wire>(pairs_[input_partner]);
      rank_[i] = i + 2;
    }

    const auto fixed_pair = n - 2;
    rank_[fixed_pair] = 0;
    rank_[fixed_pair + 1] = 1;

    for (std::size_t distance = 1; distance < n / 2; distance *= 2) {
      detail::waksman::lookup(rank_.data(), next_.data(), next_rank_.data(), n);
      detail::waksman::lookup(next_.data(), next_.data(), successor_.data(), n);
      for (std::size_t i = 0; i < n; ++i) {
        rank_[i] = std::min(rank_[i], next_rank_[i]);
      }
      next_.swap(successor_);
    }
  }

  void split_outputs(std::span<wire> sources, std::span<std::uint8_t> switches) {
    const auto n = sources.size();
    const auto upper_size = (n + 1) / 2;
    auto& lower_output = successor_;
    auto& subnetwork_order = next_;
    detail::waksman::lookup(goes_lower_.data(), sources.data(), lower_output.data(), n);

    for (std::size_t i = 0; i < switches.size(); ++i) {
      auto upper = sources[2 * i];
      auto lower = sources[2 * i + 1];
      switches[i] = lower_output[2 * i];
      obliv::ct_swap(&upper, &lower, switches[i]);

      subnetwork_order[i] = upper / 2;
      subnetwork_order[upper_size + i] = lower / 2;
    }
    if (n % 2) {
      subnetwork_order[upper_size - 1] = sources.back() / 2;
    }
    std::copy_n(subnetwork_order.begin(), n, sources.begin());
  }

  static std::size_t pair_capacity(std::size_t size) {
    if (size >= UINT32_MAX) {
      throw std::length_error("too many inputs for 32-bit switches");
    }
    return detail::waksman::padded_pair_count(size);
  }

  std::vector<std::uint64_t> pairs_;
  std::vector<wire> next_, rank_, next_rank_, successor_;
  std::vector<wire> goes_lower_, order_;
  std::vector<std::uint8_t> output_switches_;
};

} // namespace sn::sortshuffle::ser

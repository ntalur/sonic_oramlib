#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <immintrin.h>
#include <span>

#include "sonic/sortshuffle/ser/odd_even.hpp"

namespace sn::sortshuffle::detail::waksman {

inline constexpr std::size_t wire_padding = 32 - 1;

inline std::size_t padded_pair_count(std::size_t n) { return std::max<std::size_t>(8, std::bit_ceil(n)); }

#if defined(__AVX512F__)
inline void compare_vectors(std::uint64_t* left, std::uint64_t* right, bool descending) {
  const auto a = _mm512_loadu_si512(left);
  const auto b = _mm512_loadu_si512(right);
  const auto low = _mm512_min_epu64(a, b);
  const auto high = _mm512_max_epu64(a, b);
  _mm512_storeu_si512(left, descending ? high : low);
  _mm512_storeu_si512(right, descending ? low : high);
}

inline void merge_lanes(std::uint64_t* data, std::size_t first, std::size_t width) {
  const auto lanes = _mm512_setr_epi64(0, 1, 2, 3, 4, 5, 6, 7);
  const auto positions = _mm512_add_epi64(lanes, _mm512_set1_epi64(first));
  const auto descending = _mm512_test_epi64_mask(positions, _mm512_set1_epi64(width));
  auto values = _mm512_loadu_si512(data + first);

  for (auto stride = std::min<std::size_t>(width / 2, 4); stride > 0; stride /= 2) {
    const auto bit = _mm512_set1_epi64(stride);
    const auto partner = _mm512_xor_si512(lanes, bit);
    const auto other = _mm512_permutexvar_epi64(partner, values);
    const auto take_max = _mm512_test_epi64_mask(lanes, bit) ^ descending;
    values = _mm512_mask_blend_epi64(take_max, _mm512_min_epu64(values, other), _mm512_max_epu64(values, other));
  }
  _mm512_storeu_si512(data + first, values);
}
#endif

inline void sort_pairs(std::uint64_t* pairs, std::size_t n) {
#if defined(__AVX512F__)
  const auto count = padded_pair_count(n);
  std::fill(pairs + n, pairs + count, UINT64_MAX);

  for (std::size_t width = 2; width <= count; width *= 2) {
    for (auto stride = width / 2; stride >= 8; stride /= 2) {
      for (std::size_t base = 0; base < count; base += 2 * stride) {
        for (auto i = base; i < base + stride; i += 8) {
          compare_vectors(pairs + i, pairs + i + stride, (base & width) != 0);
        }
      }
    }
    for (std::size_t i = 0; i < count; i += 8) {
      merge_lanes(pairs, i, width);
    }
  }
#else
  ser::odd_even_merge_sort(std::span(pairs, n));
#endif
}

inline void lookup(
    const std::uint32_t* table, const std::uint32_t* query, std::uint32_t* result, std::size_t n
) {
#if defined(__AVX512F__)
  for (std::size_t i = 0; i < n; i += 16) {
    const auto indices = _mm512_loadu_si512(query + i);
    const auto groups = _mm512_srli_epi32(indices, 5);
    auto answer = _mm512_setzero_si512();

    for (std::size_t j = 0; j < n; j += 32) {
      const auto first = _mm512_loadu_si512(table + j);
      const auto second = _mm512_loadu_si512(table + j + 16);
      const auto values = _mm512_permutex2var_epi32(first, indices, second);
      const auto match = _mm512_cmpeq_epi32_mask(groups, _mm512_set1_epi32(j / 32));
      const auto mask = _mm512_maskz_set1_epi32(match, -1);
      answer = _mm512_ternarylogic_epi32(mask, values, answer, 0xca);
    }
    _mm512_storeu_si512(result + i, answer);
  }
#elif defined(__AVX2__)
  for (std::size_t i = 0; i < n; i += 8) {
    const auto indices = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(query + i));
    const auto groups = _mm256_srli_epi32(indices, 3);
    auto answer = _mm256_setzero_si256();

    for (std::size_t j = 0; j < n; j += 8) {
      const auto lanes = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(table + j));
      const auto values = _mm256_permutevar8x32_epi32(lanes, indices);
      const auto match = _mm256_cmpeq_epi32(groups, _mm256_set1_epi32(j / 8));
      answer = _mm256_or_si256(answer, _mm256_and_si256(match, values));
    }
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(result + i), answer);
  }
#else
  for (std::size_t i = 0; i < n; ++i) {
    std::uint32_t answer = 0;
    for (std::size_t j = 0; j < n; ++j) {
      obliv::ct_set(&answer, table[j], query[i] == j);
    }
    result[i] = answer;
  }
#endif
}

} // namespace sn::sortshuffle::detail::waksman

#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>

#include "sonic/util/log.hpp"

namespace sn::oram::zingoram::analysis {

inline constexpr unsigned overflow_bits = 80;

inline std::uint64_t zingoram_tree_height(std::uint64_t block_count, std::uint32_t eviction_rate) {
  sn::util::log::ensure(block_count > 0, "zingoram::analysis: block_count must be positive");
  sn::util::log::ensure(eviction_rate > 0, "zingoram::analysis: eviction_rate must be positive");

  // standard one-level relaxation, round N/A up to a power of two
  return std::bit_width((block_count - 1) / eviction_rate);
}

inline std::uint64_t max_eviction_rate(std::uint64_t bucket_real_size) {
  sn::util::log::ensure(bucket_real_size > 0, "zingoram::analysis: bucket_real_size must be positive");

  const auto constraint = [bucket_real_size](double candidate) {
    const double x = static_cast<double>(bucket_real_size);
    const double y = candidate;
    return x * std::log((2.0 * x) / y) + (y / 2.0) - x - std::log(4.0) >= 0.0 && y <= 2.0 * x;
  };

  double low = 1.0;
  double high = 2.0 * static_cast<double>(bucket_real_size);
  double result = low;
  while (high - low > 1e-6) {
    const double mid = (low + high) * 0.5;
    if (constraint(mid)) {
      result = mid;
      low = mid;
    } else {
      high = mid;
    }
  }
  auto integral = static_cast<std::uint64_t>(std::floor(result));
  while (integral > 0 && !constraint(static_cast<double>(integral))) {
    --integral;
  }
  sn::util::log::ensure(integral > 0, "zingoram::analysis: failed to find a valid eviction rate");
  return integral;
}

inline std::uint64_t stash_bound(
    std::uint64_t bucket_size, std::uint64_t eviction_rate, std::uint64_t security_parameter
) {
  sn::util::log::ensure(bucket_size > 0, "zingoram::analysis: bucket_size must be positive");
  sn::util::log::ensure(eviction_rate > 0, "zingoram::analysis: eviction_rate must be positive");
  sn::util::log::ensure(security_parameter > 0, "zingoram::analysis: security_parameter must be positive");

  const double Z = static_cast<double>(bucket_size);
  const double A = static_cast<double>(eviction_rate);
  const double lambda_val = static_cast<double>(security_parameter);
  const double a = A / 2.0;
  const double q = Z * std::log(Z / a) + a - Z - std::log(4.0);

  sn::util::log::ensuref(
      q > 0.0, "zingoram::analysis: invalid eviction parameters: Z=%d A=%d q=%f", bucket_size, eviction_rate, q
  );

  auto probability = [a, Z, q](std::uint64_t stash_size) {
    const double R = static_cast<double>(stash_size);
    const double numerator = std::pow(a / Z, R) * std::exp(-q);
    const double denominator = 1.0 - std::exp(-q);
    return numerator / denominator;
  };

  const double threshold = std::pow(2.0, -lambda_val);
  std::uint64_t stash_size = 1;
  double failure = probability(stash_size);
  sn::util::log::ensure(std::isfinite(failure) && failure >= 0.0, "zingoram::analysis: invalid failure probability");

  while (failure >= threshold) {
    ++stash_size;
    failure = probability(stash_size);
    sn::util::log::ensure(std::isfinite(failure), "zingoram::analysis: failed to find stash bound");
  }

  return stash_size;
}

inline std::uint64_t balls_and_bins_integer(std::uint64_t requests, std::uint64_t bins, double bits) {
  sn::util::log::ensure(bins > 0 && bits > 0, "invalid routing parameters");
  if (requests == 0 || bins == 1) {
    return requests;
  }

  // find the smallest capacity meeting the tail bound in Snoopy, theorem 3.b
  const long double mean = static_cast<long double>(requests) / bins;
  const auto target = std::log(static_cast<long double>(bins)) + bits * std::numbers::ln2_v<long double>;
  auto low = requests / bins;
  auto high = requests;
  while (high - low > 1) {
    const auto mid = low + (high - low) / 2;
    const auto excess = mid - mean;
    if (mid * std::log1p(excess / mean) - excess >= target) {
      high = mid;
    } else {
      low = mid;
    }
  }
  return high;
}

} // namespace sn::oram::zingoram::analysis

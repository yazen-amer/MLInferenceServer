#include "mlserve/input.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>
#include <stdexcept>

namespace mlserve {
std::vector<float> decode_input(std::string_view body) {
  static_assert(sizeof(float) == 4);
  static_assert(std::endian::native == std::endian::little,
                "The Phase 1 wire format requires a little-endian platform");
  if (body.size() != input_bytes) {
    throw std::invalid_argument(
        "expected exactly 602112 bytes: float32 [1,3,224,224]");
  }
  std::vector<float> input(input_elements);
  std::memcpy(input.data(), body.data(), body.size());
  if (!std::all_of(input.begin(), input.end(),
                   [](float x) { return std::isfinite(x); })) {
    throw std::invalid_argument("input contains NaN or infinity");
  }
  return input;
}

std::vector<std::size_t> top_indices(const std::vector<float> &logits,
                                     std::size_t k) {
  if (k > logits.size() ||
      !std::all_of(logits.begin(), logits.end(),
                   [](float x) { return std::isfinite(x); })) {
    throw std::invalid_argument("invalid logits or top-k");
  }
  std::vector<std::size_t> indices(logits.size());
  std::iota(indices.begin(), indices.end(), 0);
  std::partial_sort(
      indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(k),
      indices.end(), [&logits](auto a, auto b) {
        return logits[a] == logits[b] ? a < b : logits[a] > logits[b];
      });
  indices.resize(k);
  return indices;
}
} // namespace mlserve

#pragma once
#include <cstddef>
#include <string_view>
#include <vector>

namespace mlserve {
inline constexpr std::size_t input_elements = 3 * 224 * 224;
inline constexpr std::size_t input_bytes = input_elements * sizeof(float);
inline constexpr std::size_t output_elements = 1000;
// Own the decoded floats. Never alias potentially unaligned HTTP string
// storage.
std::vector<float> decode_input(std::string_view body);
std::vector<std::size_t> top_indices(const std::vector<float> &logits,
                                     std::size_t k);
} // namespace mlserve

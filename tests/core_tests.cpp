#include "mlserve/config.hpp"
#include "mlserve/input.hpp"
#include <cstring>
#include <gtest/gtest.h>
#include <limits>

TEST(Input, CopiesUnalignedBodyIntoOwnedFloats) {
  std::string storage(mlserve::input_bytes + 1, '\0');
  const float first = 1.25F;
  std::memcpy(storage.data() + 1, &first, sizeof(first));
  auto input = mlserve::decode_input(std::string_view(storage).substr(1));
  storage.clear();
  EXPECT_FLOAT_EQ(input.front(), first);
  EXPECT_EQ(input.size(), mlserve::input_elements);
}
TEST(Input, RejectsWrongByteCount) {
  EXPECT_THROW(mlserve::decode_input(""), std::invalid_argument);
  EXPECT_THROW(
      mlserve::decode_input(std::string(mlserve::input_bytes - 1, '\0')),
      std::invalid_argument);
}
TEST(Input, RejectsNaNAndInfinity) {
  for (const float invalid : {std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity()}) {
    std::string body(mlserve::input_bytes, '\0');
    std::memcpy(body.data(), &invalid, sizeof(invalid));
    EXPECT_THROW(mlserve::decode_input(body), std::invalid_argument);
  }
}
TEST(Output, SortsTiesByIndexAndPreservesInput) {
  const std::vector<float> logits{1, 3, 3, -1};
  EXPECT_EQ(mlserve::top_indices(logits, 3),
            (std::vector<std::size_t>{1, 2, 0}));
  EXPECT_EQ(logits, (std::vector<float>{1, 3, 3, -1}));
}
TEST(Output, RejectsInvalidLogitsAndK) {
  EXPECT_THROW(mlserve::top_indices({1}, 2), std::invalid_argument);
  EXPECT_THROW(
      mlserve::top_indices({std::numeric_limits<float>::quiet_NaN()}, 1),
      std::invalid_argument);
}
TEST(Config, ParsesExplicitSettings) {
  const char *args[] = {"mlserve", "--model", "model.onnx", "--port", "8081"};
  const auto config = mlserve::parse_config(5, args);
  EXPECT_EQ(config.model, "model.onnx");
  EXPECT_EQ(config.port, 8081);
}
TEST(Config, BatchBoundsAndSerialCompatibility) {
  const char *size[] = {"mlserve", "--model", "m", "--max-batch-size", "9"};
  const char *delay[] = {"mlserve", "--model", "m", "--batch-delay-ms", "101"};
  EXPECT_THROW(mlserve::parse_config(5, size), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(5, delay), std::invalid_argument);
  const char *serial[] = {
      "mlserve", "--model",          "m",  "--max-batch-size",
      "4",       "--batch-delay-ms", "10", "--mode",
      "serial"};
  const auto config = mlserve::parse_config(9, serial);
  EXPECT_EQ(config.max_batch_size, 1);
  EXPECT_EQ(config.batch_delay_ms, 0);
}
TEST(Config, RejectsMissingModelUnknownAndInvalidNumbers) {
  const char *missing[] = {"mlserve"};
  const char *port[] = {"mlserve", "--model", "m", "--port", "12junk"};
  const char *unknown[] = {"mlserve", "--bad", "value"};
  const char *absent[] = {"mlserve", "--model"};
  const char *zero[] = {"mlserve", "--model", "m", "--port", "0"};
  const char *micro[] = {"mlserve", "--model", "m", "--microbenchmark", "1"};
  EXPECT_THROW(mlserve::parse_config(1, missing), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(5, port), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(3, unknown), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(2, absent), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(5, zero), std::invalid_argument);
  EXPECT_THROW(mlserve::parse_config(5, micro), std::invalid_argument);
}

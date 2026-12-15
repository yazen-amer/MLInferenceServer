#include "mlserve/config.hpp"
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace mlserve {
namespace {
int number(std::string_view text, int minimum, int maximum) {
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size() || value < minimum ||
      value > maximum)
    throw std::invalid_argument("numeric option out of range");
  return value;
}
} // namespace
Config parse_config(int argc, const char *const *argv) {
  Config config;
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 >= argc)
      throw std::invalid_argument("each option needs a value");
    const std::string_view option(argv[i]);
    const std::string_view value(argv[i + 1]);
    if (option == "--model")
      config.model = value;
    else if (option == "--host")
      config.host = value;
    else if (option == "--port")
      config.port = number(value, 1, 65535);
    else if (option == "--microbenchmark")
      config.microbenchmark = number(value, 1, 1000000);
    else if (option == "--warmup")
      config.warmup = number(value, 0, 10000);
    else if (option == "--input")
      config.input = value;
    else
      throw std::invalid_argument("unknown option: " + std::string(option));
  }
  if (config.model.empty() || config.host.empty() ||
      (config.microbenchmark > 0 && config.input.empty()))
    throw std::invalid_argument("--model required; microbenchmark also needs --input");
  return config;
}
} // namespace mlserve

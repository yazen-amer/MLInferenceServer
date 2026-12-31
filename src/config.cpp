#include "mlserve/config.hpp"
#include <charconv>
#include <cstdlib>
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
  if (const char *token = std::getenv("MLSERVE_ADMIN_TOKEN"))
    config.admin_token = token;
  if (!config.admin_token.empty() &&
      (config.admin_token.size() < 32 || config.admin_token.size() > 128))
    throw std::invalid_argument("admin token must contain 32..128 bytes");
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
    else if (option == "--http-handlers")
      config.http_handlers = number(value, 1, 32);
    else if (option == "--inference-workers")
      config.inference_workers = number(value, 1, 8);
    else if (option == "--queue-capacity")
      config.queue_capacity = number(value, 1, 64);
    else if (option == "--max-batch-size")
      config.max_batch_size = number(value, 1, 8);
    else if (option == "--batch-delay-ms")
      config.batch_delay_ms = number(value, 0, 100);
    else if (option == "--micro-batch-size")
      config.micro_batch_size = number(value, 1, 8);
    else if (option == "--reuse-buffers")
      config.reuse_buffers = number(value, 0, 1) != 0;
    else if (option == "--drain-timeout-ms")
      config.drain_timeout_ms = number(value, 0, 30000);
    else if (option == "--mode") {
      if (value != "serial" && value != "queued")
        throw std::invalid_argument("mode must be serial or queued");
      config.serial = value == "serial";
    } else
      throw std::invalid_argument("unknown option: " + std::string(option));
  }
  if (config.model.empty() || config.host.empty() ||
      (config.microbenchmark > 0 && config.input.empty()))
    throw std::invalid_argument("--model required; microbenchmark also needs --input");
  if (config.serial) {
    config.http_handlers = 1;
    config.max_batch_size = 1;
    config.batch_delay_ms = 0;
  }
  return config;
}
} // namespace mlserve

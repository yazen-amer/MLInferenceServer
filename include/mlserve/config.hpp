#pragma once
#include <string>

namespace mlserve {
struct Config {
  std::string model;
  std::string host = "127.0.0.1";
  int port = 8081;
  int microbenchmark = 0;
  int warmup = 10;
  std::string input;
  int http_handlers = 8;
  int inference_workers = 2;
  int queue_capacity = 8;
  bool serial = false;
  int max_batch_size = 4;
  int batch_delay_ms = 2;
  int micro_batch_size = 1;
};
Config parse_config(int argc, const char *const *argv);
} // namespace mlserve

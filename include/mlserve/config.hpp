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
};
Config parse_config(int argc, const char *const *argv);
} // namespace mlserve

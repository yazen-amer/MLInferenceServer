#include "mlserve/config.hpp"
#include "mlserve/http_server.hpp"
#include "mlserve/input.hpp"
#include "mlserve/model.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace {
int microbenchmark(mlserve::Model &model, const mlserve::Config &config) {
  std::ifstream file(config.input, std::ios::binary);
  if (!file)
    throw std::invalid_argument("cannot open input file");
  const std::string body{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  auto input = mlserve::decode_input(body);
  for (int i = 0; i < config.warmup; ++i)
    (void)model.run(input);
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(config.microbenchmark));
  std::vector<float> logits;
  for (int i = 0; i < config.microbenchmark; ++i) {
    const auto start = std::chrono::steady_clock::now();
    logits = model.run(input);
    const auto end = std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
  }
  // This is a direct-call measurement, not HTTP latency or a CPU kernel-only timer.
  std::cout << nlohmann::json({{"mode", "direct_model_call"},
                               {"samples_us", samples},
                               {"last_logits", logits},
                               {"runtime", mlserve::Model::runtime_version()},
                               {"warmup", config.warmup},
                               {"startup_warmup", 3},
                               {"batch_size", 1},
                               {"intra_op_threads", 1}})
                   .dump()
            << '\n';
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const auto config = mlserve::parse_config(argc, argv);
    mlserve::Model model(config.model.c_str());
    model.warmup();
    if (config.microbenchmark > 0)
      return microbenchmark(model, config);
    if (!mlserve::serve(model, config))
      throw std::runtime_error("failed to bind/listen");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "startup/error: " << error.what() << '\n';
    return 1;
  }
}

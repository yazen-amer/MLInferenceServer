#include "mlserve/config.hpp"
#include "mlserve/http_server.hpp"
#include "mlserve/input.hpp"
#include "mlserve/model.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace {
int microbenchmark(mlserve::Model &model, const mlserve::Config &config) {
  std::ifstream file(config.input, std::ios::binary);
  if (!file)
    throw std::invalid_argument("cannot open input file");
  const std::string body{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  const auto n = static_cast<std::size_t>(config.micro_batch_size);
  if (body.size() != mlserve::input_bytes * n)
    throw std::invalid_argument("invalid batch input bytes");
  std::vector<float> input;
  input.reserve(n * mlserve::input_elements);
  for (std::size_t i = 0; i < n; ++i) {
    auto row = mlserve::decode_input(body.substr(i * mlserve::input_bytes, mlserve::input_bytes));
    input.insert(input.end(), row.begin(), row.end());
  }
  for (int i = 0; i < config.warmup; ++i)
    (void)model.run_batch(input, n);
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(config.microbenchmark));
  std::vector<float> logits;
  for (int i = 0; i < config.microbenchmark; ++i) {
    const auto start = std::chrono::steady_clock::now();
    logits = model.run_batch(input, n);
    const auto end = std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
  }
  // This is a direct-call measurement, not HTTP latency or a CPU kernel-only
  // timer.
  std::cout << nlohmann::json({{"mode", "direct_model_call"},
                               {"samples_us", samples},
                               {"last_logits", logits},
                               {"runtime", mlserve::Model::runtime_version()},
                               {"warmup", config.warmup},
                               {"startup_warmup", 3},
                               {"batch_size", n},
                               {"intra_op_threads", 1}})
                   .dump()
            << '\n';
  return 0;
}
} // namespace
int main(int argc, char **argv) {
  try {
    const auto config = mlserve::parse_config(argc, argv);
    auto model = std::make_unique<mlserve::Model>(config.model.c_str());
    model->warmup();
    if (!config.serial && config.microbenchmark == 0 && config.max_batch_size > 1)
      model->warmup(static_cast<std::size_t>(config.max_batch_size));
    if (config.microbenchmark > 0)
      return microbenchmark(*model, config);
    if (!mlserve::serve(std::move(model), config))
      throw std::runtime_error("failed to bind/listen");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "startup/error: " << error.what() << '\n';
    return 1;
  }
}

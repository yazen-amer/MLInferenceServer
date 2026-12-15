#include "mlserve/http_server.hpp"
#include "mlserve/input.hpp"
#include <chrono>
#include <httplib.h>
#include <iostream>
#include <nlohmann/json.hpp>

namespace mlserve {
namespace {
using Clock = std::chrono::steady_clock;
double micros(Clock::time_point start, Clock::time_point end) {
  return std::chrono::duration<double, std::micro>(end - start).count();
}
void json(httplib::Response &response, int status, const nlohmann::json &body) {
  response.status = status;
  response.set_content(body.dump(), "application/json");
}
} // namespace

bool serve(Model &model, const Config &config) {
  httplib::Server server;
  // Phase 1 is intentionally serial. The pending TRANSPORT queue is bounded.
  server.new_task_queue = [] { return new httplib::ThreadPool(1, 1, 16); };
  server.set_payload_max_length(input_bytes);
  server.set_read_timeout(5);
  server.set_write_timeout(5);
  server.set_keep_alive_timeout(1);
  server.set_keep_alive_max_count(1000);
  server.set_error_handler([](const auto &, auto &response) {
    json(response, response.status, {{"error", "HTTP request rejected"}});
  });
  server.Get("/healthz",
             [](const auto &, auto &response) { json(response, 200, {{"status", "alive"}}); });
  server.Get("/readyz",
             [](const auto &, auto &response) { json(response, 200, {{"status", "ready"}}); });
  server.Get("/v1/model", [](const auto &, auto &response) {
    json(response, 200,
         {{"input",
           {{"name", "images"},
            {"shape", {1, 3, 224, 224}},
            {"dtype", "float32-le"},
            {"layout", "NCHW"}}},
          {"output", {{"name", "logits"}, {"shape", {1, 1000}}}},
          {"runtime", Model::runtime_version()},
          {"http_handlers", 1},
          {"transport_pending_limit", 16},
          {"intra_op_threads", 1},
          {"graph_execution", "sequential"},
          {"graph_optimization", "all"},
          {"batch_size", 1},
          {"phase", 1}});
  });
  server.Post("/v1/models/resnet18/infer", [&model](const auto &request, auto &response) {
    const auto start = Clock::now();
    if (request.get_header_value("Content-Type") != "application/octet-stream") {
      json(response, 415, {{"error", "Content-Type must be application/octet-stream"}});
      return;
    }
    try {
      auto input = decode_input(request.body);
      const auto validated = Clock::now();
      const auto logits = model.run(input);
      const auto inferred = Clock::now();
      nlohmann::json predictions = nlohmann::json::array();
      for (const auto index : top_indices(logits, 5)) {
        predictions.push_back({{"class_id", index}, {"logit", logits[index]}});
      }
      const auto completed = Clock::now();
      json(response, 200,
           {{"predictions", predictions},
            {"batch_size", 1},
            {"timings_us",
             {{"validation", micros(start, validated)},
              {"engine", micros(validated, inferred)},
              {"postprocess", micros(inferred, completed)},
              {"handler_before_serialization", micros(start, completed)},
              {"application_queue_wait", nullptr}}}});
    } catch (const std::invalid_argument &error) {
      json(response, 400, {{"error", error.what()}});
    } catch (const std::exception &error) {
      std::cerr << "inference failed: " << error.what() << '\n';
      json(response, 500, {{"error", "inference failed"}});
    }
  });
  std::cerr << "ready host=" << config.host << " port=" << config.port
            << " runtime=" << Model::runtime_version() << " handlers=1 batch=1 intra_op=1\n";
  return server.listen(config.host, config.port);
}
} // namespace mlserve

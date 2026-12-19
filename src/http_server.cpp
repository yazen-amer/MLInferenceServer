#include "mlserve/http_server.hpp"
#include "mlserve/executor.hpp"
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
  std::unique_ptr<Executor> executor;
  if (!config.serial)
    executor = std::make_unique<Executor>(
        static_cast<std::size_t>(config.inference_workers),
        static_cast<std::size_t>(config.queue_capacity),
        Executor::BatchRunner([&model](Executor::Batch &inputs) {
          std::vector<float> packed;
          packed.reserve(inputs.size() * input_elements);
          for (const auto &input : inputs)
            packed.insert(packed.end(), input.begin(), input.end());
          auto output = model.run_batch(packed, inputs.size());
          Executor::Batch rows;
          for (std::size_t i = 0; i < inputs.size(); ++i) {
            const auto begin = output.begin() +
                               static_cast<std::ptrdiff_t>(i * output_elements);
            rows.emplace_back(
                begin, begin + static_cast<std::ptrdiff_t>(output_elements));
          }
          return rows;
        }),
        static_cast<std::size_t>(config.max_batch_size),
        std::chrono::milliseconds(config.batch_delay_ms));
  httplib::Server server;
  // Transport and inference queues are separate, finite admission boundaries.
  server.new_task_queue = [&config] {
    return new httplib::ThreadPool(
        static_cast<std::size_t>(config.http_handlers),
        static_cast<std::size_t>(config.http_handlers), 16);
  };
  server.set_payload_max_length(input_bytes);
  server.set_read_timeout(5);
  server.set_write_timeout(5);
  server.set_keep_alive_timeout(1);
  server.set_keep_alive_max_count(1000);
  server.set_error_handler([](const auto &, auto &response) {
    if (response.body.empty())
      json(response, response.status, {{"error", "HTTP request rejected"}});
  });
  server.Get("/healthz", [](const auto &, auto &response) {
    json(response, 200, {{"status", "alive"}});
  });
  server.Get("/readyz", [](const auto &, auto &response) {
    json(response, 200, {{"status", "ready"}});
  });
  server.Get("/v1/model", [&config](const auto &, auto &response) {
    json(response, 200,
         {{"input",
           {{"name", "images"},
            {"shape", {1, 3, 224, 224}},
            {"dtype", "float32-le"},
            {"layout", "NCHW"}}},
          {"output", {{"name", "logits"}, {"shape", {1, 1000}}}},
          {"runtime", Model::runtime_version()},
          {"http_handlers", config.http_handlers},
          {"mode", config.serial ? "serial" : "queued"},
          {"inference_workers", config.serial ? 0 : config.inference_workers},
          {"queue_capacity", config.serial ? 0 : config.queue_capacity},
          {"transport_pending_limit", 16},
          {"intra_op_threads", 1},
          {"graph_execution", "sequential"},
          {"graph_optimization", "all"},
          {"batch_size", 1},
          {"max_batch_size", config.max_batch_size},
          {"batch_delay_ms", config.batch_delay_ms},
          {"phase", 3}});
  });
  server.Post("/v1/models/resnet18/infer", [&model,
                                            &executor](const auto &request,
                                                       auto &response) {
    const auto start = Clock::now();
    if (request.get_header_value("Content-Type") !=
        "application/octet-stream") {
      json(response, 415,
           {{"error", "Content-Type must be application/octet-stream"}});
      return;
    }
    try {
      auto input = decode_input(request.body);
      const auto validated = Clock::now();
      std::vector<float> logits;
      double queue_wait = 0, engine = 0;
      std::int64_t start_ns = 0, end_ns = 0;
      std::size_t execution_batch_size = 1, batch_index = 0;
      if (executor) {
        auto execution = executor->submit(std::move(input)).get();
        logits = std::move(execution.logits);
        queue_wait = execution.queue_wait_us;
        engine = execution.engine_us;
        start_ns = execution.start_ns;
        end_ns = execution.end_ns;
        execution_batch_size = execution.batch_size;
        batch_index = execution.batch_index;
      } else {
        logits = model.run(input);
        const auto finished = Clock::now();
        engine = micros(validated, finished);
        start_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                       validated.time_since_epoch())
                       .count();
        end_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                     finished.time_since_epoch())
                     .count();
      }
      const auto inferred = Clock::now();
      nlohmann::json predictions = nlohmann::json::array();
      for (const auto index : top_indices(logits, 5)) {
        predictions.push_back({{"class_id", index}, {"logit", logits[index]}});
      }
      const auto completed = Clock::now();
      json(
          response, 200,
          {{"predictions", predictions},
           {"batch_size", 1},
           {"execution_batch_size", execution_batch_size},
           {"batch_index", batch_index},
           {"execution_window",
            {{"start_steady_ns", start_ns}, {"end_steady_ns", end_ns}}},
           {"timings_us",
            {{"validation", micros(start, validated)},
             {"engine", engine},
             {"postprocess", micros(inferred, completed)},
             {"handler_before_serialization", micros(start, completed)},
             {"application_queue_wait", executor ? nlohmann::json(queue_wait)
                                                 : nlohmann::json(nullptr)}}}});
    } catch (const AdmissionRejected &error) {
      response.set_header("Retry-After", "1");
      json(response, 503, {{"error", error.what()}});
    } catch (const std::invalid_argument &error) {
      json(response, 400, {{"error", error.what()}});
    } catch (const std::exception &error) {
      std::cerr << "inference failed: " << error.what() << '\n';
      json(response, 500, {{"error", "inference failed"}});
    }
  });
  std::cerr << "ready host=" << config.host << " port=" << config.port
            << " runtime=" << Model::runtime_version()
            << " handlers=" << config.http_handlers
            << " workers=" << (config.serial ? 0 : config.inference_workers)
            << " batch=1 intra_op=1\n";
  return server.listen(config.host, config.port);
}
} // namespace mlserve

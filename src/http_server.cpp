#include "mlserve/http_server.hpp"
#include "mlserve/executor.hpp"
#include "mlserve/input.hpp"
#include "mlserve/lifecycle.hpp"
#include <algorithm>
#include <chrono>
#include <httplib.h>
#include <iostream>
#include <nlohmann/json.hpp>
#include <openssl/crypto.h>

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
struct Workspace {
  std::vector<float> packed, logits;
};
struct BufferStats {
  std::mutex mutex;
  std::size_t calls = 0, growth = 0, input_peak = 0, output_peak = 0;
  void record(std::size_t old_input, std::size_t old_output, const Workspace &workspace) {
    std::lock_guard lock(mutex);
    ++calls;
    growth += static_cast<std::size_t>(workspace.packed.capacity() > old_input);
    growth += static_cast<std::size_t>(workspace.logits.capacity() > old_output);
    input_peak = std::max(input_peak, workspace.packed.capacity() * sizeof(float));
    output_peak = std::max(output_peak, workspace.logits.capacity() * sizeof(float));
  }
  nlohmann::json snapshot() {
    std::lock_guard lock(mutex);
    return {{"batch_calls", calls},
            {"capacity_growth_events", growth},
            {"max_single_worker_input_bytes", input_peak},
            {"max_single_worker_output_bytes", output_peak}};
  }
};
} // namespace

bool serve(std::unique_ptr<Model> model, const Config &config) {
  // Destruction: HTTP handlers, executor/TLS buffers, stats, gate, model.
  Lifecycle lifecycle;
  BufferStats buffers;
  std::unique_ptr<Executor> executor;
  if (!config.serial)
    executor = std::make_unique<Executor>(
        static_cast<std::size_t>(config.inference_workers),
        static_cast<std::size_t>(config.queue_capacity),
        Executor::BatchRunner([&](Executor::Batch &inputs) {
          thread_local Workspace retained;
          Workspace fresh;
          auto &workspace = config.reuse_buffers ? retained : fresh;
          auto &packed = workspace.packed;
          const auto old_input = packed.capacity(), old_output = workspace.logits.capacity();
          packed.clear();
          packed.reserve(inputs.size() * input_elements);
          for (const auto &input : inputs)
            packed.insert(packed.end(), input.begin(), input.end());
          // Every queued task still has a live HTTP admission lease. Reload
          // cannot mutate model until all those futures/handlers finish.
          model->run_batch_into(packed, inputs.size(), workspace.logits);
          buffers.record(old_input, old_output, workspace);
          const auto &output = workspace.logits;
          Executor::Batch rows;
          for (std::size_t i = 0; i < inputs.size(); ++i) {
            const auto begin = output.begin() + static_cast<std::ptrdiff_t>(i * output_elements);
            rows.emplace_back(begin, begin + static_cast<std::ptrdiff_t>(output_elements));
          }
          return rows;
        }),
        static_cast<std::size_t>(config.max_batch_size),
        std::chrono::milliseconds(config.batch_delay_ms));
  httplib::Server server;
  // Transport and inference queues are separate, finite admission boundaries.
  server.new_task_queue = [&config] {
    return new httplib::ThreadPool(static_cast<std::size_t>(config.http_handlers),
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
  server.Get("/healthz",
             [](const auto &, auto &response) { json(response, 200, {{"status", "alive"}}); });
  server.Get("/readyz", [&](const auto &, auto &response) {
    const auto state = lifecycle.snapshot().state;
    json(response, state == Lifecycle::State::Ready ? 200 : 503,
         {{"status", Lifecycle::name(state)}});
  });
  server.Get("/v1/model", [&](const auto &, auto &response) {
    const auto state = lifecycle.snapshot();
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
          {"generation", state.generation},
          {"lifecycle", Lifecycle::name(state.state)},
          {"inflight_requests", state.active},
          {"reuse_buffers", config.reuse_buffers},
          {"workspace_stats", buffers.snapshot()},
          {"admin_enabled", !config.admin_token.empty()},
          {"phase", 4}});
  });
  const auto authorized = [&](const auto &request, auto &response) {
    if (config.admin_token.empty()) {
      json(response, 404, {{"error", "admin disabled"}});
      return false;
    }
    const std::string expected = "Bearer " + config.admin_token;
    const auto provided = request.get_header_value("Authorization");
    if (provided.size() != expected.size() ||
        CRYPTO_memcmp(provided.data(), expected.data(), expected.size()) != 0) {
      response.set_header("WWW-Authenticate", "Bearer");
      json(response, 401, {{"error", "admin token required"}});
      return false;
    }
    if (!request.body.empty()) {
      json(response, 400, {{"error", "admin body must be empty"}});
      return false;
    }
    return true;
  };
  const auto control_reply = [&](auto &response, Lifecycle::Result result) {
    if (result == Lifecycle::Result::Busy)
      json(response, 409, {{"error", "control operation busy"}});
    else if (result == Lifecycle::Result::Timeout) {
      response.set_header("Retry-After", "1");
      json(response, 503, {{"error", "drain timed out; admission remains closed"}});
    } else {
      const auto state = lifecycle.snapshot();
      json(response, 200,
           {{"state", Lifecycle::name(state.state)}, {"generation", state.generation}});
    }
  };
  server.Post("/admin/drain", [&](const auto &request, auto &response) {
    if (authorized(request, response))
      control_reply(response, lifecycle.drain(std::chrono::milliseconds(config.drain_timeout_ms)));
  });
  server.Post("/admin/resume", [&](const auto &request, auto &response) {
    if (authorized(request, response))
      control_reply(response, lifecycle.resume());
  });
  server.Post("/admin/reload", [&](const auto &request, auto &response) {
    if (!authorized(request, response))
      return;
    try {
      auto result = lifecycle.reload(std::chrono::milliseconds(config.drain_timeout_ms), [&] {
        auto candidate = std::make_unique<Model>(config.model.c_str());
        candidate->warmup();
        if (!config.serial && config.max_batch_size > 1)
          candidate->warmup(static_cast<std::size_t>(config.max_batch_size));
        model.swap(candidate); // old model released before reopening admission
      });
      control_reply(response, result);
    } catch (const std::exception &) {
      json(response, 500, {{"error", "reload failed; previous model retained"}});
    }
  });
  server.Post("/v1/models/resnet18/infer", [&](const auto &request, auto &response) {
    const auto start = Clock::now();
    if (request.get_header_value("Content-Type") != "application/octet-stream") {
      json(response, 415, {{"error", "Content-Type must be application/octet-stream"}});
      return;
    }
    try {
      auto input = decode_input(request.body);
      const auto validated = Clock::now();
      auto lease = lifecycle.acquire();
      if (!lease) {
        response.set_header("Retry-After", "1");
        json(response, 503, {{"error", "model admission closed"}});
        return;
      }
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
        logits = model->run(input);
        const auto finished = Clock::now();
        engine = micros(validated, finished);
        start_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(validated.time_since_epoch())
                .count();
        end_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(finished.time_since_epoch())
                     .count();
      }
      const auto inferred = Clock::now();
      nlohmann::json predictions = nlohmann::json::array();
      for (const auto index : top_indices(logits, 5)) {
        predictions.push_back({{"class_id", index}, {"logit", logits[index]}});
      }
      const auto completed = Clock::now();
      json(response, 200,
           {{"predictions", predictions},
            {"batch_size", 1},
            {"model_generation", lease->generation()},
            {"execution_batch_size", execution_batch_size},
            {"batch_index", batch_index},
            {"execution_window", {{"start_steady_ns", start_ns}, {"end_steady_ns", end_ns}}},
            {"timings_us",
             {{"validation", micros(start, validated)},
              {"engine", engine},
              {"postprocess", micros(inferred, completed)},
              {"handler_before_serialization", micros(start, completed)},
              {"application_queue_wait",
               executor ? nlohmann::json(queue_wait) : nlohmann::json(nullptr)}}}});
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
            << " runtime=" << Model::runtime_version() << " handlers=" << config.http_handlers
            << " workers=" << (config.serial ? 0 : config.inference_workers)
            << " batch=1 intra_op=1\n";
  return server.listen(config.host, config.port);
}
} // namespace mlserve

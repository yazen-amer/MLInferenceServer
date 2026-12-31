#pragma once
#include <onnxruntime_cxx_api.h>
#include <vector>

namespace mlserve {
class Model {
public:
  explicit Model(const char *path);
  std::vector<float> run(std::vector<float> &input);
  std::vector<float> run_batch(std::vector<float> &input, std::size_t batch_size);
  void warmup(std::size_t batch_size = 1);
  void run_batch_into(std::vector<float> &input, std::size_t batch_size,
                      std::vector<float> &output);
  static const char *runtime_version();

private:
  // Destruction is reverse declaration order: session must die before
  // environment.
  Ort::Env environment_{ORT_LOGGING_LEVEL_WARNING, "mlserve"};
  Ort::Session session_{nullptr};
};
} // namespace mlserve

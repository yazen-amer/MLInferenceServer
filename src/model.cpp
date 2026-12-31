#include "mlserve/model.hpp"
#include "mlserve/input.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace mlserve {
Model::Model(const char *path) {
  Ort::SessionOptions options;
  options.SetIntraOpNumThreads(1);
  options.SetInterOpNumThreads(1);
  options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
  options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
  session_ = Ort::Session(environment_, path, options);
  if (session_.GetInputCount() != 1 || session_.GetOutputCount() != 1) {
    throw std::invalid_argument("model must have one input and one output");
  }
  Ort::AllocatorWithDefaultOptions allocator;
  const auto in_name = session_.GetInputNameAllocated(0, allocator);
  const auto out_name = session_.GetOutputNameAllocated(0, allocator);
  auto in_type = session_.GetInputTypeInfo(0);
  auto out_type = session_.GetOutputTypeInfo(0);
  const auto in = in_type.GetTensorTypeAndShapeInfo();
  const auto out = out_type.GetTensorTypeAndShapeInfo();
  const auto expected_in = std::vector<int64_t>{-1, 3, 224, 224};
  const auto expected_out = std::vector<int64_t>{-1, 1000};
  if (std::string(in_name.get()) != "images" || std::string(out_name.get()) != "logits" ||
      in.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT ||
      out.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || in.GetShape() != expected_in ||
      out.GetShape() != expected_out) {
    throw std::invalid_argument("model contract must be float32 "
                                "images:[N,3,224,224] -> logits:[N,1000]");
  }
}

std::vector<float> Model::run(std::vector<float> &input) { return run_batch(input, 1); }

std::vector<float> Model::run_batch(std::vector<float> &input, std::size_t batch_size) {
  std::vector<float> output;
  run_batch_into(input, batch_size, output);
  return output;
}

void Model::run_batch_into(std::vector<float> &input, std::size_t batch_size,
                           std::vector<float> &output) {
  if (batch_size < 1 || batch_size > 8 || input.size() != input_elements * batch_size)
    throw std::invalid_argument("invalid input element count");
  const auto n = static_cast<int64_t>(batch_size);
  const std::array<int64_t, 4> shape{n, 3, 224, 224};
  auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
  // ORT borrows this storage for read-only input; the caller owns it through
  // Run.
  auto tensor =
      Ort::Value::CreateTensor(memory, input.data(), input.size(), shape.data(), shape.size());
  const char *names[] = {"images"};
  const char *outputs[] = {"logits"};
  Ort::RunOptions run_options;
  auto result = session_.Run(run_options, names, &tensor, 1, outputs, 1);
  if (result.size() != 1 || !result[0].IsTensor() ||
      result[0].GetTensorTypeAndShapeInfo().GetShape() != std::vector<int64_t>{n, 1000}) {
    throw std::runtime_error("unexpected inference output shape");
  }
  const auto *data = result[0].GetTensorData<float>();
  if (!std::all_of(data, data + output_elements * batch_size,
                   [](float x) { return std::isfinite(x); })) {
    throw std::runtime_error("inference produced nonfinite logits");
  }
  output.assign(data, data + output_elements * batch_size);
}

void Model::warmup(std::size_t batch_size) {
  if (batch_size < 1 || batch_size > 8)
    throw std::invalid_argument("invalid warmup batch size");
  std::vector<float> input(input_elements * batch_size, 0.0F);
  for (int i = 0; i < 3; ++i)
    (void)run_batch(input, batch_size);
}
const char *Model::runtime_version() { return OrtGetApiBase()->GetVersionString(); }
} // namespace mlserve

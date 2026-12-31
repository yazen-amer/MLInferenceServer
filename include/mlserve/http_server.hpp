#pragma once
#include "mlserve/config.hpp"
#include "mlserve/model.hpp"
#include <memory>

namespace mlserve {
bool serve(std::unique_ptr<Model> model, const Config &config);
} // namespace mlserve

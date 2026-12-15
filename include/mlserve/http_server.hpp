#pragma once
#include "mlserve/config.hpp"
#include "mlserve/model.hpp"

namespace mlserve {
bool serve(Model &model, const Config &config);
} // namespace mlserve

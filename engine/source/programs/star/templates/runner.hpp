#pragma once

#include "components/steps.hpp"

#include <limits>

namespace game {

class Runner final : public star::GameObject {
  public:
    Runner() { setTickEnabled(true); }

  private:
    void onTick(float) noexcept override {
        auto *steps = tryGetComponent<Steps>();
        if (steps && steps->count < std::numeric_limits<int>::max()) {
            ++steps->count;
        }
    }
};

namespace type_runner {
inline star::GameObjectType describe() { return star::makeGameObjectType<Runner>("game::Runner"); }
} // namespace type_runner

} // namespace game

#pragma once
#include "rhi/rhi.hpp"

namespace star::rhi {
[[nodiscard]] STAR_RHI_API std::expected<std::unique_ptr<Device>, DeviceError>
createD3D11Device(const DeviceCreateInfo &create_info = {});
} // namespace star::rhi

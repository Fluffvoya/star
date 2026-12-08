#pragma once

#include "rhi/rhi.hpp"

namespace star::rhi {

[[nodiscard]] STAR_RHI_API std::expected<std::unique_ptr<Device>, DeviceError>
createMetalDevice(const DeviceCreateInfo &create_info = {});

} // namespace star::rhi

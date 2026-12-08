#pragma once

#include <directx/d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <D3D12MemAlloc.h>

#include <expected>
#include <memory>
#include <string_view>
#include <type_traits>

namespace star::rhi {

struct D3D12RuntimeError {
    std::string_view operation;
    HRESULT result;
};

struct D3D12Runtime {
    struct LoaderDeleter {
        void operator()(HMODULE library) const noexcept { FreeLibrary(library); }
    };

    std::unique_ptr<std::remove_pointer_t<HMODULE>, LoaderDeleter> loader;
    Microsoft::WRL::ComPtr<ID3D12DeviceFactory> device_factory;
    Microsoft::WRL::ComPtr<IDXGIFactory6> dxgi_factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    Microsoft::WRL::ComPtr<D3D12MA::Allocator> allocator;
    D3D_SHADER_MODEL shader_model{};
    bool enhanced_barriers = false;
};

[[nodiscard]] std::expected<D3D12Runtime, D3D12RuntimeError>
createD3D12Runtime(bool enable_debug_layer = false, bool enable_gpu_validation = false) noexcept;

} // namespace star::rhi

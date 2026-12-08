#include "d3d12_runtime.hpp"

#include <bit>
#include <directx/d3d12sdklayers.h>

namespace star::rhi {

using Microsoft::WRL::ComPtr;

std::expected<D3D12Runtime, D3D12RuntimeError> createD3D12Runtime(bool enable_debug_layer,
                                                                  bool enable_gpu_validation) noexcept {
    D3D12Runtime runtime;
    runtime.loader.reset(LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
    if (!runtime.loader) {
        return std::unexpected(D3D12RuntimeError{"Load d3d12.dll", HRESULT_FROM_WIN32(GetLastError())});
    }
    const auto address = GetProcAddress(runtime.loader.get(), "D3D12GetInterface");
    if (!address) {
        return std::unexpected(D3D12RuntimeError{"Find D3D12GetInterface", HRESULT_FROM_WIN32(GetLastError())});
    }
    const auto get_interface = std::bit_cast<decltype(&D3D12GetInterface)>(address);
    ComPtr<ID3D12SDKConfiguration1> sdk_configuration;
    auto result = get_interface(CLSID_D3D12SDKConfiguration, IID_ID3D12SDKConfiguration1,
                                reinterpret_cast<void **>(sdk_configuration.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"D3D12GetInterface", result});
    }

    result = sdk_configuration->CreateDeviceFactory(D3D12_SDK_VERSION, ".\\D3D12\\", IID_ID3D12DeviceFactory,
                                                    reinterpret_cast<void **>(runtime.device_factory.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"CreateDeviceFactory", result});
    }

    ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred_settings;
    result = runtime.device_factory->GetConfigurationInterface(CLSID_D3D12DeviceRemovedExtendedData,
                                                               IID_ID3D12DeviceRemovedExtendedDataSettings,
                                                               reinterpret_cast<void **>(dred_settings.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"Get DRED settings", result});
    }
    dred_settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);

    if (enable_debug_layer || enable_gpu_validation) {
        ComPtr<ID3D12Debug1> debug;
        result = runtime.device_factory->GetConfigurationInterface(CLSID_D3D12Debug, IID_ID3D12Debug1,
                                                                   reinterpret_cast<void **>(debug.GetAddressOf()));
        if (FAILED(result)) {
            return std::unexpected(D3D12RuntimeError{"Get D3D12 debug layer", result});
        }
        debug->EnableDebugLayer();
        debug->SetEnableGPUBasedValidation(enable_gpu_validation);
    }

    result = CreateDXGIFactory1(IID_PPV_ARGS(runtime.dxgi_factory.GetAddressOf()));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"CreateDXGIFactory1", result});
    }

    auto device_result = DXGI_ERROR_NOT_FOUND;
    for (UINT index = 0; !runtime.device; ++index) {
        result = runtime.dxgi_factory->EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(runtime.adapter.ReleaseAndGetAddressOf()));
        if (result == DXGI_ERROR_NOT_FOUND) {
            return std::unexpected(D3D12RuntimeError{"Create D3D12 device on a hardware adapter", device_result});
        }
        if (FAILED(result)) {
            return std::unexpected(D3D12RuntimeError{"EnumAdapterByGpuPreference", result});
        }
        DXGI_ADAPTER_DESC1 description{};
        result = runtime.adapter->GetDesc1(&description);
        if (FAILED(result) || (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            continue;
        }
        device_result =
            runtime.device_factory->CreateDevice(runtime.adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_ID3D12Device,
                                                 reinterpret_cast<void **>(runtime.device.ReleaseAndGetAddressOf()));
        if (device_result == E_OUTOFMEMORY) {
            return std::unexpected(D3D12RuntimeError{"CreateDevice", device_result});
        }
    }

    D3D12_FEATURE_DATA_SHADER_MODEL shader_model{D3D_SHADER_MODEL_6_6};
    result = runtime.device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"Check shader model", result});
    }
    runtime.shader_model = shader_model.HighestShaderModel;

    D3D12_FEATURE_DATA_D3D12_OPTIONS12 options{};
    result = runtime.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &options, sizeof(options));
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"Check Enhanced Barriers", result});
    }
    runtime.enhanced_barriers = options.EnhancedBarriersSupported != FALSE;

    D3D12MA::ALLOCATOR_DESC allocator_desc{};
    allocator_desc.pDevice = runtime.device.Get();
    allocator_desc.pAdapter = runtime.adapter.Get();
    result = D3D12MA::CreateAllocator(&allocator_desc, runtime.allocator.GetAddressOf());
    if (FAILED(result)) {
        return std::unexpected(D3D12RuntimeError{"Create D3D12MA allocator", result});
    }
    return runtime;
}

} // namespace star::rhi

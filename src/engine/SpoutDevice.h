#pragma once

#include <d3d11.h>
#include <wrl/client.h>

// A Direct3D 11 device for one Spout input or output; null when the machine has none.
inline Microsoft::WRL::ComPtr<ID3D11Device> createSpoutDevice()
{
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                      D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr);
    return device;
}

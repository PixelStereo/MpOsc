#include "SharedInput.h"
#include "SpoutDevice.h"

#include <pxs/texshare/spout.h>

using Microsoft::WRL::ComPtr;

namespace {
QImage::Format imageFormat(DXGI_FORMAT format)
{
    switch (format) {
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return QImage::Format_ARGB32;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return QImage::Format_RGBA8888;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return QImage::Format_BGR30;
    case DXGI_FORMAT_R16G16B16A16_UNORM:
        return QImage::Format_RGBA64;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return QImage::Format_RGBA16FPx4;
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
        return QImage::Format_RGBA32FPx4;
    default:
        return QImage::Format_Invalid;
    }
}

class SpoutInput final : public SharedInput {
public:
    SpoutInput(ComPtr<ID3D11Device> device, std::unique_ptr<pxs::texshare::spout::Receiver> receiver)
        : device(std::move(device)), receiver(std::move(receiver))
    {
        this->device->GetImmediateContext(context.GetAddressOf());
    }

    QImage frame() override
    {
        bool isNew = false;
        auto *texture = static_cast<ID3D11Texture2D *>(receiver->frame(nullptr, nullptr, &isNew));
        if (!texture || !isNew) return {};
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (!desc.Width || !desc.Height || desc.Width > 8192 || desc.Height > 8192)
            return {};
        const auto pixelFormat = imageFormat(desc.Format);
        if (pixelFormat == QImage::Format_Invalid) return {};

        if (!staging || width != desc.Width || height != desc.Height || format != desc.Format) {
            desc.BindFlags = 0;
            desc.MiscFlags = 0;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.ReleaseAndGetAddressOf())))
                return {};
            width = desc.Width;
            height = desc.Height;
            format = desc.Format;
        }
        context->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE pixels{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &pixels))) return {};
        const auto image = QImage(static_cast<const uchar *>(pixels.pData), int(width), int(height),
                                  qsizetype(pixels.RowPitch), pixelFormat)
                               .convertToFormat(QImage::Format_RGB32);
        context->Unmap(staging.Get(), 0);
        return image;
    }

private:
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<pxs::texshare::spout::Receiver> receiver;  // released before the device
    ComPtr<ID3D11Texture2D> staging;
    unsigned width = 0, height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};
}

QList<SharedSender> sharedSenders()
{
    QList<SharedSender> result;
    // Spout names are bytes in the system's code page
    for (const auto &sender : pxs::texshare::spout::senders()) {
        const auto name = QString::fromLocal8Bit(sender.name.data(), qsizetype(sender.name.size()));
        result.append({name, name});
    }
    return result;
}

std::unique_ptr<SharedInput> openSharedSender(const QString &id)
{
    auto device = createSpoutDevice();
    if (!device) return {};
    auto receiver = pxs::texshare::spout::createReceiver(device.Get(), id.toLocal8Bit().toStdString());
    if (!receiver) return {};
    return std::make_unique<SpoutInput>(std::move(device), std::move(receiver));
}

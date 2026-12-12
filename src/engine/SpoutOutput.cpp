#include "VideoOutput.h"
#include "SpoutDevice.h"

#include <pxs/texshare/spout.h>

using Microsoft::WRL::ComPtr;

namespace {
class SpoutOutput final : public VideoOutput {
public:
    SpoutOutput(ComPtr<ID3D11Device> device, std::unique_ptr<pxs::texshare::spout::Sender> sender)
        : device(std::move(device)), sender(std::move(sender))
    {
        this->device->GetImmediateContext(context.GetAddressOf());
    }

    QString senderId() const override
    {
        return QString::fromLocal8Bit(sender->sourceId().c_str());
    }

    void publish(const QImage &image, double) override
    {
        const auto pixels = image.convertToFormat(QImage::Format_ARGB32);
        if (pixels.isNull()) return;
        if (!texture || size != pixels.size()) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = UINT(pixels.width());
            desc.Height = UINT(pixels.height());
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf()))) return;
            size = pixels.size();
        }
        context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.constBits(), UINT(pixels.bytesPerLine()), 0);
        sender->send(texture.Get());
    }

private:
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::unique_ptr<pxs::texshare::spout::Sender> sender;  // released before the device
    ComPtr<ID3D11Texture2D> texture;
    QSize size;
};
}

std::unique_ptr<VideoOutput> openSpoutOutput(const QString &name)
{
    auto device = createSpoutDevice();
    if (!device) return {};
    auto sender = pxs::texshare::spout::createSender(device.Get(), name.toLocal8Bit().toStdString());
    if (!sender) return {};
    return std::make_unique<SpoutOutput>(std::move(device), std::move(sender));
}

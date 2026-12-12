#include "VideoOutput.h"

#include <pxs/texshare/syphon.h>

#import <Metal/Metal.h>

namespace {
class SyphonOutput final : public VideoOutput {
public:
    SyphonOutput(id<MTLDevice> device, std::unique_ptr<pxs::texshare::syphon::Server> server)
        : device(device), queue([device newCommandQueue]), server(std::move(server)) {}

    QString senderId() const override { return QString::fromStdString(server->sourceId()); }

    void publish(const QImage &image, double) override
    {
        @autoreleasepool {
            // Syphon wants the bottom row first.
            const auto pixels = image.mirrored().convertToFormat(QImage::Format_ARGB32);
            if (pixels.isNull()) return;
            if (!texture || texture.width != NSUInteger(pixels.width()) || texture.height != NSUInteger(pixels.height())) {
                auto *description = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                    width:pixels.width() height:pixels.height() mipmapped:NO];
                texture = [device newTextureWithDescriptor:description];
            }
            if (!texture) return;
            [texture replaceRegion:MTLRegionMake2D(0, 0, pixels.width(), pixels.height()) mipmapLevel:0
                withBytes:pixels.constBits() bytesPerRow:pixels.bytesPerLine()];
            id<MTLCommandBuffer> command = [queue commandBuffer];
            if (!server->record((__bridge void *)command, (__bridge void *)texture)) return;
            [command commit];
            [command waitUntilCompleted];
            if (command.status == MTLCommandBufferStatusCompleted) server->publish();
        }
    }

private:
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    std::unique_ptr<pxs::texshare::syphon::Server> server;
    id<MTLTexture> texture = nil;
};
}

std::unique_ptr<VideoOutput> openSyphonOutput(const QString &name)
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return {};
        auto server = pxs::texshare::syphon::createServer((__bridge void *)device, name.toStdString());
        if (!server) return {};
        return std::make_unique<SyphonOutput>(device, std::move(server));
    }
}

#include "SharedInput.h"

#include <pxs/texshare/syphon.h>

#import <Metal/Metal.h>

namespace {
class SyphonInput final : public SharedInput {
public:
    SyphonInput(id<MTLDevice> device, std::unique_ptr<pxs::texshare::syphon::Client> client)
        : device(device), queue([device newCommandQueue]), client(std::move(client)) {}

    QImage frame() override
    {
        @autoreleasepool {
            bool isNew = false;
            id<MTLTexture> texture = (__bridge id<MTLTexture>)client->frame(nullptr, nullptr, &isNew);
            if (!isNew || !texture || !texture.width || !texture.height || texture.width > 8192 || texture.height > 8192)
                return {};
            const NSUInteger stride = (texture.width * 4 + 255) & ~NSUInteger(255);
            const NSUInteger bytes = stride * texture.height;
            if (buffer.length < bytes)
                buffer = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
            if (!buffer) return {};

            id<MTLCommandBuffer> command = [queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [command blitCommandEncoder];
            [blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                sourceSize:MTLSizeMake(texture.width, texture.height, 1) toBuffer:buffer
                destinationOffset:0 destinationBytesPerRow:stride destinationBytesPerImage:bytes];
            [blit endEncoding];
            [command commit];
            [command waitUntilCompleted];
            if (command.status != MTLCommandBufferStatusCompleted) return {};
            // Read the BGRA surface in sender order. The source menu controls vertical orientation.
            return QImage(static_cast<const uchar *>(buffer.contents), int(texture.width), int(texture.height),
                          qsizetype(stride), QImage::Format_ARGB32).convertToFormat(QImage::Format_RGB32);
        }
    }

private:
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    std::unique_ptr<pxs::texshare::syphon::Client> client;
    id<MTLBuffer> buffer = nil;
};
}

QList<SharedSender> sharedSenders()
{
    QList<SharedSender> result;
    for (const auto &server : pxs::texshare::syphon::servers()) {
        const auto name = QString::fromStdString(server.name);
        result.append({QString::fromStdString(server.id), name.isEmpty() ? QStringLiteral("Syphon") : name});
    }
    return result;
}

std::unique_ptr<SharedInput> openSharedSender(const QString &sender)
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return {};
        auto client = pxs::texshare::syphon::createClient((__bridge void *)device, sender.toStdString());
        if (!client) return {};
        return std::make_unique<SyphonInput>(device, std::move(client));
    }
}

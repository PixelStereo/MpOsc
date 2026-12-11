#include "SharedInput.h"
#include "VideoOutput.h"

#include <pxs/av/ndi.h>

#include <QCoreApplication>
#include <QDir>
#include <QSysInfo>
#include <QtMath>

#include <limits>
#include <utility>

namespace {

using namespace pxs::av;

LoadOptions runtimeOptions()
{
#ifdef Q_OS_MACOS
    const auto frameworks = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../Frameworks");
    return {frameworks.toStdString()};
#else
    return {};
#endif
}

class NdiInput final : public SharedInput {
public:
    explicit NdiInput(std::unique_ptr<VideoReceiver> receiver) : receiver(std::move(receiver)) {}

    QImage frame() override
    {
        const auto *picture = receiver->capture(0);
        if (!picture) return {};
        QImage::Format format;
        switch (picture->format) {
        case PixelFormat::Bgra: format = QImage::Format_ARGB32; break;
        case PixelFormat::Bgrx: format = QImage::Format_RGB32; break;
        case PixelFormat::Rgba: format = QImage::Format_RGBA8888; break;
        case PixelFormat::Rgbx: format = QImage::Format_RGBX8888; break;
        default: return {};
        }
        // The runtime owns the captured pixels up to the next capture.
        return QImage(picture->data, picture->width, picture->height, picture->stride, format).copy();
    }

private:
    std::unique_ptr<VideoReceiver> receiver;
};

class NdiOutput final : public VideoOutput {
public:
    NdiOutput(QString name, std::unique_ptr<VideoSender> sender)
        : name(std::move(name)), host(QSysInfo::machineHostName().section('.', 0, 0)), sender(std::move(sender)) {}

    QString senderId() const override { return name; }

    bool matchesSender(const QString &id) const override
    {
        const auto suffix = QStringLiteral(" (%1)").arg(name);
        return id == name || (id.endsWith(suffix) &&
            id.chopped(suffix.size()).section('.', 0, 0).compare(host, Qt::CaseInsensitive) == 0);
    }

    void publish(const QImage &image, double fps) override
    {
        const auto pixels = image.convertToFormat(QImage::Format_ARGB32);
        if (pixels.isNull() || pixels.bytesPerLine() > std::numeric_limits<int>::max()) return;
        sender->send({pixels.constBits(), pixels.width(), pixels.height(), int(pixels.bytesPerLine()), PixelFormat::Bgra,
                      qRound(qBound(1.0, fps, 240.0) * 1000), 1000});
    }

private:
    QString name;
    QString host;
    std::unique_ptr<VideoSender> sender;
};

} // namespace

bool ndiAvailable()
{
    return ndi::runtime(runtimeOptions()).ok;
}

QList<SharedSender> ndiSenders()
{
    static std::unique_ptr<Finder> finder;
    if (!finder) finder = ndi::createFinder(runtimeOptions());
    QList<SharedSender> senders;
    if (finder)
        for (const auto &source : finder->sources())
            senders.append({QString::fromStdString(source.id), QString::fromStdString(source.name)});
    return senders;
}

std::unique_ptr<SharedInput> openNdiSender(const QString &id)
{
    ReceiverOptions options;
    options.name = "MpOsc";
    options.load = runtimeOptions();
    auto receiver = ndi::createReceiver(id.toStdString(), options);
    if (!receiver) return {};
    return std::make_unique<NdiInput>(std::move(receiver));
}

std::unique_ptr<VideoOutput> openNdiOutput(const QString &name)
{
    SenderOptions options;
    options.name = name.toStdString();
    options.load = runtimeOptions();
    auto sender = ndi::createSender(options);
    if (!sender) return {};
    return std::make_unique<NdiOutput>(name, std::move(sender));
}

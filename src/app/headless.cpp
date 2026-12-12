#include "AnalysisFrame.h"
#include "MediaPipeClient.h"
#include "MediaPipeRuntime.h"
#include "Signals.h"
#include "VideoInput.h"
#include <pxs/core/net/server.h>
#include <pxs/core/tree/oscquery.h>

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMediaDevices>
#include <QTimer>
#include <csignal>
#include <cstdio>

namespace {
using namespace pxs::core;
volatile std::sig_atomic_t stopping = 0;
void interrupt(int) { stopping = 1; }

void publish(tree::Tree &tree, QMap<QString, bool> &states, const QJsonObject &result)
{
    const auto values = signalsFor(result);
    auto update = tree.beginUpdate();
    for (auto it = values.begin(); it != values.end(); ++it) {
        const auto address = it.key();
        const auto path = address.toStdString();
        const auto type = signalType(address);
        if (type == SignalType::Bool) {
            if (!tree.find(path)) {
                auto &node = tree.add(path);
                node.type = "T";
                node.access = 1;
                node.get = [&states, address] { return ValueList{states.value(address)}; };
            }
            const bool on = it.value() != 0;
            if (states.contains(address) && states.value(address) == on) continue;
            states[address] = on;
            tree.changed(path);
        } else {
            if (!tree.find(path)) tree.addSignal(path, signalTypeTag(type).toStdString());
            tree.fire(path, {type == SignalType::Int ? Value(int(it.value())) : Value(float(it.value()))});
        }
    }
}

int fail(const QString &reason)
{
    std::fprintf(stderr, "%s\n", qPrintable(reason));
    return 2;
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser cli;
    cli.addHelpOption();
    cli.addOptions({
        {"describe", "Print the control namespace and exit."},
        {"input", "Camera index (camera:0) or video file.", "source"},
        {"replay", "Read one recorded MediaPipe result per line at 30 Hz.", "file"},
        {"osc-port", "OSC port (0 selects a free port).", "port", "47821"},
        {"http-port", "OSCQuery port (0 selects a free port).", "port", "47822"},
        {"lan", "Listen beyond localhost and announce the service."},
        {"target", "Send tracking data to IPv4:port.", "host:port"},
        {"seconds", "Stop after this many seconds.", "duration"},
    });
    cli.process(app);
    if (!cli.positionalArguments().isEmpty()) return fail("Unexpected argument");
    DetectionOptions detection;
    QMap<QString, bool> states;
    tree::Tree tree;
    auto binding = mountDetection(tree, detection);
    if (!binding) return fail(QString::fromStdString(binding.error()));
    struct Tracking {
        bool face = true, hands = false, body = false;
        int mask() const { return (face ? 4 : 0) | (hands ? 2 : 0) | (body ? 8 : 0); }
    } tracking;
    auto toggle = [&](const char *name, bool &value) {
        auto &node = tree.add(std::string("/tracking/") + name);
        node.type = "T";
        node.access = 3;
        node.get = [&value] { return ValueList{value}; };
        node.set = [&value](const ValueList &args) {
            if (args.size() != 1) return false;
            value = args.front().truthy();
            return true;
        };
    };
    toggle("face", tracking.face);
    toggle("hands", tracking.hands);
    toggle("body", tracking.body);
    if (cli.isSet("describe")) {
        std::puts(tree::describeJson(tree).c_str());
        return 0;
    }
    if (cli.isSet("input") == cli.isSet("replay")) return fail("Choose --input or --replay");
    net::ServiceOptions options;
    options.localOnly = !cli.isSet("lan");
    bool ok = false;
    options.oscPort = cli.value("osc-port").toUShort(&ok);
    if (!ok) return fail("Invalid OSC port");
    options.httpPort = cli.value("http-port").toUShort(&ok);
    if (!ok) return fail("Invalid HTTP port");
    if (cli.isSet("seconds")) {
        const int seconds = cli.value("seconds").toInt(&ok);
        if (!ok || seconds < 1 || seconds > 2147483) return fail("Invalid duration");
        QTimer::singleShot(seconds * 1000, &app, &QCoreApplication::quit);
    }
    net::Loop loop;
    net::OscService server(loop, tree, "MpOsc");
    if (!server.start(options)) return fail("Could not start OSCQuery");
    if (cli.isSet("target")) {
        const auto parts = cli.value("target").split(':');
        if (parts.size() != 2 || !parts.last().toUShort() ||
            !server.addTarget(parts.first().toStdString(), parts.last().toUShort())) return fail("Invalid target");
    }
    std::fprintf(stderr, "MpOsc OSC %u HTTP %u\n", unsigned(server.oscPort()), unsigned(server.httpPort()));
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
    QTimer network;
    QObject::connect(&network, &QTimer::timeout, &app, [&] {
        if (stopping) app.quit();
        else loop.runOnce(0);
    });
    network.start(5);
    if (cli.isSet("replay")) {
        QFile input(cli.value("replay"));
        if (!input.open(QIODevice::ReadOnly)) return fail(input.errorString());
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            if (input.atEnd()) return app.quit();
            const auto result = QJsonDocument::fromJson(input.readLine(16 * 1024 * 1024));
            if (!result.isObject()) return app.exit(fail("Invalid result record"));
            publish(tree, states, result.object());
        });
        timer.start(33);
        return app.exec();
    }

    if (!QFileInfo(pythonExecutable(runtimeFolder())).isExecutable()) return fail("MediaPipe runtime missing");
    VideoInput video;
    MediaPipeClient worker;
    QByteArray submitted;
    int mask = 0;
    QObject::connect(&worker, &MediaPipeClient::statusChanged, &app, [](const QString &message, const QString &details) {
        std::fprintf(stderr, "%s %s\n", qPrintable(message), qPrintable(details));
    });
    QObject::connect(&worker, &MediaPipeClient::trackingLost, &app, [&] { app.exit(1); });
    QObject::connect(&worker, &MediaPipeClient::resultReady, &app, [&](const QJsonObject &result) {
        if (mask == tracking.mask() && submitted == detectionPacket(detection)) publish(tree, states, result);
    });
    QObject::connect(&video, &VideoInput::errorOccurred, &app, [&](const QString &error) { app.exit(fail(error)); });
    QObject::connect(&video, &VideoInput::frameReady, &app, [&](const QImage &frame) {
        if (!worker.isReady() || worker.isBusy() || !tracking.mask() || frame.isNull()) return;
        const auto image = analysisFrame(frame, 640);
        submitted = detectionPacket(detection);
        mask = tracking.mask();
        worker.send(frameHeader(image, mask, submitted, 1), image);
    });
    const auto source = cli.value("input");
    if (source.startsWith("camera:")) {
        const auto cameras = QMediaDevices::videoInputs();
        const int index = source.mid(7).toInt(&ok);
        if (!ok || index < 0 || index >= cameras.size() || !video.startCamera(cameras.at(index).id(), 0))
            return fail("Camera unavailable");
    } else {
        if (!QFileInfo(source).isFile()) return fail("Input file missing");
        video.openFile(source);
    }
    worker.start();
    const int status = app.exec();
    video.stop();
    worker.shutdown();
    return status;
}

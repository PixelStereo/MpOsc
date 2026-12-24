// The worker is started again after a failure: once when it never worked, each time when it had been answering for a while.
// A stand-in for Python answers the frames, and leaves after the number of them written in `limit`.
#include "MediaPipeClient.h"
#include "MediaPipeRuntime.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTimer>
#include <cstdio>

static void write(const QString &path, const QByteArray &text)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(text);
}

// The workers seen ready, within `ms`, when each leaves after `limit` frames
static int startsWith(int limit, int wanted, int ms)
{
    write(runtimeFolder() + "/limit", QByteArray::number(limit));
    MediaPipeClient client;
    int starts = 0;
    QEventLoop loop;
    const auto send = [&client] { client.send("4 4", QImage(QSize(4, 4), QImage::Format_RGBA8888)); };
    QObject::connect(&client, &MediaPipeClient::statusChanged, &loop, [&](const QString &text) {
        if (text != "MediaPipe ready") return;
        if (++starts == wanted) loop.quit();
        else QTimer::singleShot(0, &client, send);
    });
    QObject::connect(&client, &MediaPipeClient::resultReady, &loop, [&] { QTimer::singleShot(0, &client, send); });
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    client.start();
    loop.exec();
    return starts;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto root = runtimeFolder();
    QDir().mkpath(root + "/.venv/bin");
    write(root + "/worker.py", R"(import os, sys
limit = int(open(os.path.join(sys.argv[1], 'limit')).read())
print('{"ready": true}', flush=True)
for n in range(limit):
    header = sys.stdin.buffer.readline().split()
    if not header: break
    sys.stdin.buffer.read(4 * 4 * 4)
    print('{"frame_id": %d, "inference_ms": 1}' % int(header[-1]), flush=True)
sys.exit(3)
)");
    const auto python = pythonExecutable(root);
    write(python, "#!/bin/sh\nfor root; do :; done\nexec '" PYTHON "' \"$root/worker.py\" \"$root\"\n");
    QFile::setPermissions(python, QFile::permissions(python) | QFile::ExeOwner | QFile::ExeUser);
    if (const int n = startsWith(150, 4, 20000); n != 4) return std::printf("a steady worker was started %d times, not 4\n", n), 1;
    if (const int n = startsWith(1, 3, 3000); n != 2) return std::printf("a failing worker was started %d times, not 2\n", n), 2;
    std::puts("worker: ok");
}

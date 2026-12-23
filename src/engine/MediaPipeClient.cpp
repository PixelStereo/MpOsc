#include "MediaPipeClient.h"

#include "MediaPipeRuntime.h"
#include "Worker.h"

#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QTimer>

MediaPipeClient::MediaPipeClient(QObject *parent) : QObject(parent)
{
    watchdog.setSingleShot(true);
    connect(&watchdog, &QTimer::timeout, this, [this] {
        fail(ready ? QStringLiteral("MediaPipe frame timed out") : QStringLiteral("MediaPipe startup timed out"));
    });
    connect(&worker, &QProcess::readyReadStandardOutput, this, [this] {
        while (!failing && !shuttingDown && worker.canReadLine()) {
            const auto response = QJsonDocument::fromJson(worker.readLine());
            if (!response.isObject()) {
                fail("Invalid MediaPipe response");
                return;
            }
            const auto result = response.object();
            if (!ready) {
                if (!result.value("ready").toBool()) {
                    fail(result.value("error").toString("Invalid MediaPipe startup response"));
                    return;
                }
                ready = true;
                watchdog.stop();
                emit statusChanged("MediaPipe ready", {});
                continue;
            }
            if (!busy || !result.value("frame_id").isDouble() ||
                result.value("frame_id").toInteger(-1) != frameId) {
                fail("Unexpected MediaPipe frame response");
                return;
            }
            if (result.contains("error")) {
                fail(result.value("error").toString("MediaPipe frame failed"));
                return;
            }
            if (!result.value("inference_ms").isDouble()) {
                fail("Incomplete MediaPipe frame response");
                return;
            }
            watchdog.stop();
            busy = false;
            ++results;
            emit resultReady(result);
        }
    });
    connect(&worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) fail("MediaPipe could not start: " + worker.errorString());
        else if (error == QProcess::WriteError || error == QProcess::ReadError)
            fail("MediaPipe I/O error: " + worker.errorString());
    });
    connect(&worker, &QProcess::readyReadStandardError, this, [this] {
        log = (log + worker.readAllStandardError()).right(4096);
    });
    connect(&worker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exitStatus) {
        if (shuttingDown) return;
        if (failing) {
            restart();
        } else {
            fail(exitStatus == QProcess::CrashExit ? QStringLiteral("MediaPipe crashed (%1)").arg(code)
                                                   : QStringLiteral("MediaPipe exited (%1)").arg(code));
        }
    });
}

MediaPipeClient::~MediaPipeClient() { shutdown(); }

void MediaPipeClient::start()
{
    if (shuttingDown || worker.state() != QProcess::NotRunning) return;
    failing = false;
    results = 0;
    log.clear();
    const auto root = runtimeFolder();
    const auto python = pythonExecutable(root);
    if (!QFileInfo(python).isExecutable()) {
        emit statusChanged("MediaPipe runtime missing", python);
        return;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("MPLBACKEND", "Agg");
    if (retried || !environment.contains("NYXMAP_MEDIAPIPE_DELEGATE"))
        environment.insert("NYXMAP_MEDIAPIPE_DELEGATE", "cpu");
    worker.setProcessEnvironment(environment);
    watchdog.start(15000);
    worker.start(python, {"-I", "-u", "-c", QString::fromUtf8(workerScript), root});
}

void MediaPipeClient::shutdown()
{
    shuttingDown = true;
    watchdog.stop();
    worker.closeWriteChannel();
    if (worker.state() != QProcess::NotRunning && !worker.waitForFinished(300)) {
        worker.kill();
        worker.waitForFinished(1000);
    }
}

void MediaPipeClient::send(QByteArray header, const QImage &frame)
{
    if (!ready || busy) return;
    header += ' ' + QByteArray::number(++frameId) + '\n';
    header.append(reinterpret_cast<const char *>(frame.constBits()), frame.sizeInBytes());
    busy = true;
    watchdog.start(10000);
    if (worker.write(header) != header.size()) fail("Could not send frame to MediaPipe");
}

void MediaPipeClient::fail(const QString &reason)
{
    if (failing || shuttingDown) return;
    failing = true;
    ready = busy = false;
    watchdog.stop();
    emit statusChanged(reason, QString::fromUtf8(log));
    emit trackingLost();
    if (worker.state() == QProcess::NotRunning) restart();
    else worker.kill();
}

void MediaPipeClient::restart()
{
    if (shuttingDown || (retried && results < steadyResults)) return;
    retried = true;
    QTimer::singleShot(250, this, &MediaPipeClient::start);
}

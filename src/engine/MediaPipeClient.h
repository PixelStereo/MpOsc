#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

class QImage;

// Owns the Python MediaPipe worker: starts it (once more on failure, on CPU; again after
// each failure of a worker that had been answering for a while), sends one frame at a time and
// reports each reply. Nothing here knows about the interface.
class MediaPipeClient : public QObject {
    Q_OBJECT
public:
    explicit MediaPipeClient(QObject *parent = nullptr);
    ~MediaPipeClient() override;

    void start();
    // Stops the worker without reporting its exit.
    void shutdown();
    bool isReady() const { return ready; }
    // True from send() until the reply arrives: only one frame is in flight.
    bool isBusy() const { return busy; }
    void send(QByteArray header, const QImage &frame);

signals:
    void statusChanged(const QString &text, const QString &details);
    void trackingLost();
    void resultReady(const QJsonObject &result);

private:
    void fail(const QString &reason);
    void restart();

    QProcess worker;
    QTimer watchdog;
    static constexpr int steadyResults = 100; // answered this many: its next failure is a new one
    qint64 frameId = 0;
    int results = 0; // since it started
    QByteArray log;
    bool ready = false, busy = false, retried = false, shuttingDown = false, failing = false;
};

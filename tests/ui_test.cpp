#include <pxs/ChainCards.h>
#include <pxs/FilterEditor.h>
#include "CameraChoice.h"
#include "Configuration.h"
#include "HoverHints.h"
#include <pxs/LoopPump.h>
#include <pxs/core/net/loop.h>
#include <pxs/core/interaction/describe.h>
#include <pxs/core/oscquery/description.h>
#include <pxs/core/oscquery/answer.h>
#include <pxs/core/osc/codec.h>
#include "SignalFilters.h"
#include "SignalPanel.h"
#include <pxs/devicemanager/Manager.h>
#include <pxs/devicemanager/Pages.h>
#include "Theme.h"
#include "VideoPreview.h"
#include "Signals.h"
#include "TrackingPublisher.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QNetworkDatagram>
#include <QJsonObject>
#include <QCheckBox>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QLabel>
#include <QMimeData>
#include <QListWidget>
#include <QTimer>
#include <QTemporaryDir>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QUdpSocket>
#include <QtTest>

namespace {
// The datagram of one OSC message, as the Qt socket delivers it
QByteArray encodeDatagram(const pxs::core::osc::Message &message)
{
    const auto bytes = pxs::core::osc::encode(message);
    return QByteArray(reinterpret_cast<const char *>(bytes.data()), qsizetype(bytes.size()));
}

// A frame of the worker, with a jaw that opens to `jaw`
QJsonObject frame(double jaw)
{
    return QJsonObject{{"face", QJsonArray{QJsonObject{{"expressions", QJsonObject{{"jawOpen", jaw}}}}}}};
}

FilterChain slowChain()
{
    auto smooth = InteractionStage::made(InteractionFilter::AttackRelease);
    smooth.value(0) = 0.5; // attack, seconds
    smooth.value(1) = 0.5; // release
    auto hold = InteractionStage::made(InteractionFilter::Average);
    return {smooth, hold};
}
}

class UiTest : public QObject {
    pxs::core::net::Loop loop;       // the network of every panel and device registry of a test
    pxs::LoopPump pump{loop};

    Q_OBJECT
private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("PixelStereoTest");
        QCoreApplication::setApplicationName("MpOscUiTest");
        QSettings().clear();
        applyInterfacePalette(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    }

    void init() { QSettings().clear(); } // each test starts without the filters the last one saved

    void aSignalShowsItsPinBeforeItHasBeenPinned()
    {
        SignalPanel panel(loop);
        panel.update(frame(0.5));

        auto *pin = panel.findChild<QToolButton *>("signalPin");
        QVERIFY(pin);
        QVERIFY(!pin->isChecked());
        QVERIFY(!pin->icon().isNull());

        // The global tool-button padding once squeezed the rendered pin to a dot.
        const auto rendered = pin->grab().toImage();
        const int minInk = qGray(QApplication::palette().color(QPalette::ButtonText).rgb()) - 20;
        int inkPixels = 0;
        for (int y = 0; y < rendered.height(); ++y)
            for (int x = 0; x < rendered.width(); ++x)
                if (qGray(rendered.pixel(x, y)) >= minInk) ++inkPixels;
        QVERIFY(inkPixels >= 4);

        const auto unpinned = pin->icon().cacheKey();
        pin->click();
        QVERIFY(pin->isChecked());
        QVERIFY(!pin->icon().isNull());
        QVERIFY(pin->icon().cacheKey() != unpinned);
    }

    void signalBranchesFoldIndependently()
    {
        SignalPanel panel(loop);
        const QJsonObject hand{{"right", false}, {"gesture", "Victory"}};
        panel.update(QJsonObject{{"hands", QJsonArray{hand}}});
        QTreeWidgetItem *left = nullptr;
        QTreeWidgetItem *gestures = nullptr;
        for (auto *tree : panel.findChildren<QTreeWidget *>()) {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                const auto path = (*it)->data(0, Qt::UserRole).toString();
                if (path == "/hands/left") left = *it;
                if (path == "/hands/left/gesture") gestures = *it;
            }
        }
        QVERIFY(left && gestures);
        QCOMPARE(gestures->parent(), left);
        QCOMPARE(left->text(0), QStringLiteral("/left"));
        QVERIFY(left->isExpanded());
        QVERIFY(!gestures->isExpanded());
        panel.setFilter("victory");
        QVERIFY(gestures->isExpanded());
        panel.setFilter({});
        QVERIFY(left->isExpanded());
        QVERIFY(!gestures->isExpanded());
    }

    void filtersShowAnEmptyStateUntilASignalIsSelected()
    {
        SignalPanel panel(loop);
        panel.show();
        const auto *empty = panel.findChild<QLabel *>("emptySignalFilters");
        const auto *editor = panel.findChild<pxs::filterview::FilterEditor *>();
        QVERIFY(empty && editor);
        QVERIFY(empty->isVisible());
        QVERIFY(!editor->isVisible());

        panel.update(frame(0.5));
        panel.selectSignal("/face/jawOpen");
        QVERIFY(!empty->isVisible());
        QVERIFY(editor->isVisible());

        panel.selectSignal({});
        QVERIFY(empty->isVisible());
        QVERIFY(!editor->isVisible());
    }

    void theDeviceManagerShowsOnlyOsc()
    {
        SignalPanel panel(loop);
        panel.showDevices();
        auto *manager = panel.findChild<pxs::devicemanager::Manager *>();
        QVERIFY(manager);
        QCOMPARE(manager->pageCount(), 1);
        QVERIFY(qobject_cast<pxs::devicemanager::OscPage *>(manager->page(0)));
        QVERIFY(!QSettings().contains("devices/registry"));
    }

    void selectingALandmarkHighlightsTheSamePointInTheMirroredPreview()
    {
        QJsonArray points;
        for (int i = 0; i < 15; ++i) points.append(QJsonArray());
        points.append(QJsonArray{0.25, 0.50, -0.25}); // the left wrist
        const QJsonObject pose{{"pose", QJsonArray{QJsonObject{{"points", points}}}}};
        const auto values = signalsFor(pose);
        const QString address = QStringLiteral("/body/left/wrist/x");
        QVERIFY(!values.contains("/body/landmark/15/x"));
        QVERIFY(values.contains(address));
        QCOMPARE(values.value(address), 0.25);

        VideoPreview preview;
        preview.resize(100, 100);
        preview.mirror = true;
        preview.showLandmarks = false;
        QImage source(100, 100, QImage::Format_RGB32);
        source.fill(Qt::black);
        preview.showFrame(source, pose, QRectF(0.1, 0.2, 0.4, 0.4));

        SignalPanel panel(loop);
        panel.setLandmarkSelected([&](std::optional<LandmarkRef> landmark) { preview.highlightLandmark(landmark); });
        panel.resize(700, 500);
        panel.show();
        panel.update(pose);
        panel.setFilter("Left wrist");
        QTreeWidget *bodyTable = nullptr;
        QTreeWidgetItem *row = nullptr;
        for (auto *table : panel.findChildren<QTreeWidget *>())
            for (QTreeWidgetItemIterator it(table); *it; ++it)
                if ((*it)->data(0, Qt::UserRole).toString() == address) {
                    bodyTable = table;
                    row = *it;
                }
        QVERIFY(row && !row->isHidden());
        QCOMPARE(row->data(0, Qt::AccessibleTextRole).toString(), QStringLiteral("left wrist · x"));
        const auto position = bodyTable->visualItemRect(row).center();
        QMouseEvent move(QEvent::MouseMove, position, bodyTable->viewport()->mapToGlobal(position),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(bodyTable->viewport(), &move);

        QImage rendered(100, 100, QImage::Format_RGB32);
        preview.render(&rendered);
        QCOMPARE(rendered.pixelColor(80, 40), QColor(Qt::black));
        bodyTable->setCurrentItem(row);
        preview.render(&rendered);
        QCOMPARE(rendered.pixelColor(80, 40), QColor("#ffe087"));
        bodyTable->clearSelection();
        preview.render(&rendered);
        QCOMPARE(rendered.pixelColor(80, 40), QColor(Qt::black));
    }

    void aJsonConfigurationRoundTripsSignalsDevicesAndVideo()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings(directory.filePath("local.ini"), QSettings::IniFormat);
        settings.setValue("video/detectionThreshold", 0.8125f);
        settings.setValue("video/trackingThreshold", 0.125f);
        const QByteArray cameraId("camera\0id", 9);
        const QRectF roi(0.125, 0.125, 0.5, 0.5);
        const QString filtersKey = QStringLiteral("signals/body/left/wrist/x/filters");
        const auto filters = chainToText(invertChain("/body/left/wrist/x"));
        const auto clip = directory.filePath("loop.mov");
        QFile movie(clip);
        QVERIFY(movie.open(QIODevice::WriteOnly));
        movie.close();
        settings.setValue("source/file", clip);
        settings.setValue("source/positionMs", 1250);
        settings.setValue("source/active", true);
        settings.setValue("overlay/poseVisibility", 65);
        settings.setValue("output/omt/enabled", true);
        settings.setValue("output/omt/videoOpacity", 35);
        settings.setValue("output/ndi/enabled", true);
        settings.setValue("output/ndi/videoOpacity", 20);
        settings.setValue("output/ndi/landmarkOpacity", 75);
        settings.setValue("osc/muted", true);
        settings.setValue("video/cameraId", cameraId);
        settings.setValue("video/roi", roi);
        settings.setValue("window/geometry", QByteArray("local geometry"));
        settings.setValue("window/collapsed/body/left", true);
        settings.setValue("signals/body/left/wrist/x/send", true);
        settings.setValue("draw/body/left/wrist", false);
        settings.setValue(filtersKey, filters);
        settings.setValue("devices/registry", QByteArrayLiteral(R"({"devices":[],"endpoints":[]})"));

        const auto path = directory.filePath("test.mposc");
        QString error;
        QVERIFY2(mposc::saveConfigurationFile(path, settings, error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto json = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(json.value("version").toInt(), 3);
        QVERIFY(json.value("devices").toObject().value("endpoints").isArray());
        const auto signal = json.value("signals").toObject().value("/body/left/wrist/x").toObject();
        QVERIFY(signal.value("send").toBool());
        QVERIFY(signal.value("filters").isArray());
        const auto draw = json.value("draw").toObject();
        QVERIFY(draw.contains("/body/left/wrist"));
        QVERIFY(!draw.value("/body/left/wrist").toBool());
        QVERIFY(json.value("window").toObject().contains("geometry"));
        const auto source = json.value("source").toObject();
        QCOMPARE(source.value("file").toString(), QStringLiteral("loop.mov"));
        QCOMPARE(source.value("positionMs").toInt(), 1250);
        QVERIFY(source.value("active").toBool());

        const auto restored = mposc::readConfigurationFile(path, error);
        QVERIFY2(restored.has_value(), qPrintable(error));
        QCOMPARE(restored->value("video/detectionThreshold").toFloat(), 0.8125f);
        QCOMPARE(restored->value("video/trackingThreshold").toFloat(), 0.125f);
        QCOMPARE(restored->value("video/cameraId").toByteArray(), cameraId);
        QCOMPARE(restored->value("video/roi").toRectF(), roi);
        QCOMPARE(mposc::resolveVideoPath(path, restored->value("source/file").toString()), clip);
        QCOMPARE(restored->value("source/positionMs").toLongLong(), qint64(1250));
        QCOMPARE(restored->value("overlay/poseVisibility").toInt(), 65);
        QCOMPARE(restored->value("output/omt/videoOpacity").toInt(), 35);
        QVERIFY(restored->value("output/omt/enabled").toBool());
        QVERIFY(restored->value("output/ndi/enabled").toBool());
        QCOMPARE(restored->value("output/ndi/videoOpacity").toInt(), 20);
        QCOMPARE(restored->value("output/ndi/landmarkOpacity").toInt(), 75);
        QVERIFY(restored->value("osc/muted").toBool());
        QCOMPARE(restored->value(filtersKey).toString(), filters);
        QVERIFY(restored->contains("draw/body/left/wrist"));
        QVERIFY(!restored->value("draw/body/left/wrist").toBool());
        mposc::applyConfigurationSettings(settings, *restored);
        QVERIFY(settings.value("window/collapsed/body/left").toBool());
        QCOMPARE(settings.value("window/geometry").toByteArray(), QByteArray("local geometry"));
    }

    void configurationSavesOnlyNonDefaultSignalSettings()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings(directory.filePath("local.ini"), QSettings::IniFormat);
        settings.setValue("signals/body/nose/x/send", false);
        settings.setValue("signals/body/nose/x/pinned", false);
        settings.setValue("signals/body/nose/x/filters", QStringLiteral(R"({"filters":[]})"));
        settings.setValue("signals/body/nose/y/send", true);
        settings.setValue("signals/body/nose/y/pinned", false);
        settings.setValue("signals/body/nose/z/pinned", true);
        settings.setValue("signals/face/position/x/filters", chainToText(invertChain("/face/position/x")));
        settings.setValue("draw/body/nose", true);
        settings.setValue("draw/face/position", false);

        const auto path = directory.filePath("sparse.mposc");
        QString error;
        QVERIFY2(mposc::saveConfigurationFile(path, settings, error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto json = QJsonDocument::fromJson(file.readAll()).object();
        const auto savedSignals = json.value("signals").toObject();
        QCOMPARE(savedSignals.size(), 3);
        QVERIFY(!savedSignals.contains("/body/nose/x"));
        QCOMPARE(savedSignals.value("/body/nose/y").toObject(), (QJsonObject{{"send", true}}));
        QCOMPARE(savedSignals.value("/body/nose/z").toObject(), (QJsonObject{{"pinned", true}}));
        QVERIFY(!savedSignals.value("/face/position/x").toObject().value("filters").toArray().isEmpty());
        QCOMPARE(json.value("draw").toObject(), (QJsonObject{{"/face/position", false}}));

        const auto restored = mposc::readConfigurationFile(path, error);
        QVERIFY2(restored.has_value(), qPrintable(error));
        QVERIFY(restored->value("signals/body/nose/y/send").toBool());
        QVERIFY(restored->value("signals/body/nose/z/pinned").toBool());
        QVERIFY(!restored->contains("signals/body/nose/x/send"));
        QVERIFY(!restored->contains("draw/body/nose"));
        QVERIFY(restored->contains("draw/face/position"));
        QVERIFY(!restored->value("draw/face/position").toBool());
    }

    void invalidConfigurationIsRejected()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QString error;
        const auto invalidPath = directory.filePath("invalid.mposc");
        QFile invalid(invalidPath);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        QVERIFY(invalid.write(R"({"format":"mposc","version":3,"video":{"roi":"invalid"}})") > 0);
        invalid.close();
        QVERIFY(!mposc::readConfigurationFile(invalidPath, error));
        QVERIFY(error.contains("video/roi"));
    }

    void drawIsSharedByTheAxesOfOneBodyLandmark()
    {
        SignalPanel panel(loop);
        QSet<QString> hidden;
        panel.setLandmarkDrawingChanged([&](const QSet<QString> &points) { hidden = points; });
        QJsonArray points;
        for (int i = 0; i < 15; ++i) points.append(QJsonArray());
        points.append(QJsonArray{0.25, 0.50, -0.25});
        const QJsonObject pose{{"pose", QJsonArray{QJsonObject{{"points", points}}}}};
        panel.update(pose);

        QCheckBox *x = nullptr, *y = nullptr;
        for (auto *check : panel.findChildren<QCheckBox *>()) {
            if (check->accessibleName() == "Draw /body/left/wrist/x") x = check;
            if (check->accessibleName() == "Draw /body/left/wrist/y") y = check;
        }
        QVERIFY(x && y);
        QVERIFY(x->isChecked() && y->isChecked());
        x->setChecked(false);
        QVERIFY(!y->isChecked());
        QVERIFY(hidden.contains("/body/left/wrist"));

        SignalPanel restored(loop);
        restored.setLandmarkDrawingChanged([&](const QSet<QString> &points) { hidden = points; });
        QVERIFY(hidden.contains("/body/left/wrist"));

        y->setChecked(true);
        QVERIFY(x->isChecked());
        QVERIFY(hidden.isEmpty());
        QVERIFY(!QSettings().contains("draw/body/left/wrist"));
    }

    void bulkDrawAppliesBeforeLandmarksAreDetected()
    {
        SignalPanel panel(loop);
        auto *hide = panel.findChild<QPushButton *>("hideAllLandmarks");
        auto *show = panel.findChild<QPushButton *>("showAllLandmarks");
        QVERIFY(hide && show);

        hide->click();
        QVERIFY(QSettings().contains("draw/body/left/ankle"));
        QVERIFY(QSettings().contains("draw/face/position"));
        QVERIFY(QSettings().contains("draw/hands/right/wrist"));

        const QJsonArray points{QJsonArray(), QJsonArray{0.5, 0.25, 0}};
        panel.update(QJsonObject{{"face", QJsonArray{QJsonObject{{"points", points}}}}});
        auto checks = panel.findChildren<QCheckBox *>();
        const auto draw = std::find_if(checks.begin(), checks.end(), [](const QCheckBox *box) {
            return box->accessibleName() == "Draw /face/position/x";
        });
        QVERIFY(draw != checks.end());
        QVERIFY(!(*draw)->isChecked());

        show->click();
        QVERIFY((*draw)->isChecked());
        QVERIFY(!QSettings().contains("draw/body/left/ankle"));
        QVERIFY(!QSettings().contains("draw/face/position"));
        QVERIFY(!QSettings().contains("draw/hands/right/wrist"));
    }

    void faceAndHandsExposeDrawOnlyForTheirCoordinateSignals()
    {
        const QJsonArray facePoints{QJsonArray(), QJsonArray{0.50, 0.25, 0}};
        const auto hand = [](double x, bool right) {
            QJsonArray points;
            // Not braces around the one point: MSVC copies it instead of nesting it
            points.append(QJsonArray{x, 0.50, 0});
            for (int i = 1; i < 9; ++i) points.append(QJsonArray{-1, -1, 0});
            return QJsonObject{{"right", right}, {"score", 1.0}, {"points", points}};
        };
        const QJsonObject tracked{{"face", QJsonArray{QJsonObject{{"points", facePoints}}}},
                                  {"hands", QJsonArray{hand(0.25, false), hand(0.75, true)}}};
        QSet<QString> hidden;
        SignalPanel panel(loop);
        panel.setLandmarkDrawingChanged([&](const QSet<QString> &points) { hidden = points; });
        panel.update(tracked);
        QMap<QString, QCheckBox *> boxes;
        for (auto *box : panel.findChildren<QCheckBox *>())
            if (box->accessibleName().startsWith("Draw ")) boxes.insert(box->accessibleName().mid(5), box);
        QCOMPARE(boxes.size(), 6);
        for (const auto *path : {"/face/position/x", "/face/position/y", "/hands/left/wrist/x",
                                 "/hands/left/wrist/y", "/hands/right/wrist/x", "/hands/right/wrist/y"})
            QVERIFY(boxes.contains(path));
        boxes.value("/face/position/y")->setChecked(false);
        boxes.value("/hands/left/wrist/x")->setChecked(false);
        QVERIFY(!boxes.value("/face/position/x")->isChecked());
        QVERIFY(!boxes.value("/hands/left/wrist/y")->isChecked());
        QVERIFY(boxes.value("/hands/right/wrist/y")->isChecked());

        QImage image(100, 100, QImage::Format_RGB32);
        image.fill(Qt::black);
        TrackingOverlayOptions options;
        options.handLabels = options.handConfidence = false;
        options.hiddenLandmarks = hidden;
        QPainter painter(&image);
        drawTrackingOverlay(painter, image.rect(), tracked, false, options);
        highlightTrackedLandmark(painter, image.rect(), tracked, false, options,
                                 *landmarkForSignal("/face/position/x"));
        painter.end();
        QCOMPARE(image.pixelColor(50, 25), QColor("#ffe087"));
        QCOMPARE(image.pixelColor(25, 50), QColor(Qt::black));
        QCOMPARE(image.pixelColor(75, 50), QColor("#e4edf6"));
    }

    void oscQueryControlsShareTheSignalPanelState()
    {
        using pxs::core::Value;
        using namespace pxs::core::tree;
        Tree tree;
        SignalPanel panel(loop);
        panel.setSignalControlChanged([&](const QString &address) { tree.changed(address.toStdString()); });
        panel.setSignalKnown([&](const QString &address) {
            tree.addSignal(address.toStdString(), "f");
            panel.addOscSignalControls(tree, address);
        });
        const QJsonArray points{QJsonArray(), QJsonArray{0.25, 0.50, 0}};
        panel.update(QJsonObject{{"face", QJsonArray{QJsonObject{{"points", points}}}}});

        const auto describe = [&](const char *path) {
            return QJsonDocument::fromJson(QByteArray::fromStdString(pxs::core::oscquery::answerRequest(tree, {}, "GET", path).body)).object();
        };
        constexpr auto send = "/face/position/x/send";
        constexpr auto pin = "/face/position/x/pin";
        constexpr auto draw = "/face/position/draw";
        for (const auto *path : {send, pin, draw}) {
            const auto info = describe(path);
            QCOMPARE(info.value("TYPE").toString(), QStringLiteral("T"));
            QCOMPARE(info.value("ACCESS").toInt(), 3);
            QVERIFY(info.value("VALUE").toArray().at(0).isBool());
        }
        QCOMPARE(tree.find("/face/position/x")->kind(), Kind::Signal);
        QVERIFY(!tree.find("/face/position/x/draw"));

        QCOMPARE(tree.apply(pin, {Value(true)}), 1);
        QCOMPARE(tree.apply(draw, {Value(false)}), 1);
        QCOMPARE(tree.apply(send, {Value(true)}), 1);
        QVERIFY(describe(pin).value("VALUE").toArray().at(0).toBool());
        QVERIFY(!describe(draw).value("VALUE").toArray().at(0).toBool());
        QVERIFY(describe(send).value("VALUE").toArray().at(0).toBool());

        QCheckBox *drawY = nullptr, *sendX = nullptr;
        for (auto *table : panel.findChildren<QTreeWidget *>()) {
            for (QTreeWidgetItemIterator it(table); *it; ++it) {
                const auto address = (*it)->data(0, Qt::UserRole).toString();
                if (address == "/face/position/x") {
                    QVERIFY(!(*it)->parent()); // pinned table
                    sendX = table->itemWidget(*it, 2)->findChild<QCheckBox *>();
                }
                if (address == "/face/position/y") drawY = table->itemWidget(*it, 3)->findChild<QCheckBox *>();
            }
        }
        QVERIFY(drawY && sendX);
        QVERIFY(!drawY->isChecked());
        QVERIFY(sendX->isChecked());
        drawY->setChecked(true);
        sendX->setChecked(false);
        QVERIFY(describe(draw).value("VALUE").toArray().at(0).toBool());
        QVERIFY(!describe(send).value("VALUE").toArray().at(0).toBool());
        QVERIFY(QSettings().value("signals/face/position/x/pinned").toBool());
    }

    void bodyTrackingRendersHeadPointsWithoutFaceTracking()
    {
        QImage image(100, 100, QImage::Format_RGB32);
        image.fill(Qt::black);
        const QJsonArray points{QJsonArray{0.5, 0.2, 0}, QJsonArray{0.55, 0.15, 0}};
        const QJsonObject pose{{"pose", QJsonArray{QJsonObject{{"points", points}}}}};
        QPainter painter(&image);
        drawTrackingOverlay(painter, image.rect(), pose, false, {});
        painter.end();
        QCOMPARE(image.pixelColor(50, 20), QColor("#e4edf6"));
        QCOMPARE(image.pixelColor(55, 15), QColor("#5dd9ff"));

        image.fill(Qt::black);
        TrackingOverlayOptions options;
        options.hiddenLandmarks.insert("/body/nose");
        QVERIFY(painter.begin(&image));
        drawTrackingOverlay(painter, image.rect(), pose, false, options);
        painter.end();
        QCOMPARE(image.pixelColor(50, 20), QColor(Qt::black));
        QCOMPARE(image.pixelColor(55, 15), QColor("#5dd9ff"));
    }

    void zeroLineThicknessHidesConnectionsButKeepsPoints()
    {
        QImage image(100, 100, QImage::Format_RGB32);
        const QJsonArray points{QJsonArray{0.25, 0.5}, QJsonArray{0.75, 0.5}};
        const QJsonObject pose{{"pose", QJsonArray{QJsonObject{{"points", points}}}}};
        const auto render = [&](const TrackingOverlayOptions &options) {
            image.fill(Qt::black);
            QPainter painter(&image);
            drawTrackingOverlay(painter, image.rect(), pose, false, options);
        };

        TrackingOverlayOptions options;
        render(options);
        QVERIFY(image.pixelColor(50, 50) != QColor(Qt::black));
        options.strokeScale = 0;
        render(options);
        QCOMPARE(image.pixelColor(50, 50), QColor(Qt::black));
        QCOMPARE(image.pixelColor(25, 50), QColor("#e4edf6"));
    }

    void aPresetRestoresFiltersByAnatomicalOscAddress()
    {
        const QString address = QStringLiteral("/body/left/wrist/x");
        const QString key = QStringLiteral("signals/body/left/wrist/x/filters");
        QJsonArray points;
        for (int i = 0; i < 15; ++i) points.append(QJsonArray());
        points.append(QJsonArray{0.25, 0.50, -0.25});
        const QJsonObject pose{{"pose", QJsonArray{QJsonObject{{"points", points}}}}};
        {
            SignalPanel panel(loop);
            panel.update(pose);
            panel.setChainOf(address, invertChain(address));
        }
        const auto filters = QSettings().value(key);
        QVERIFY(!filters.toString().isEmpty());

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings preset(directory.filePath("wrist.mposc"), QSettings::IniFormat);
        preset.setValue(key, filters);
        preset.setValue("signals/body/landmark/15/x/filters", filters);
        preset.sync();
        QSettings().remove("signals");

        SignalPanel restored(loop);
        restored.restoreRows(preset);
        QCOMPARE(chainToText(restored.chainOf(address)), filters.toString());
        QVERIFY(restored.chainOf("/body/landmark/15/x").empty());
        double value = -1;
        restored.setSignalFired([&](const QString &path, const QVariant &sample) {
            if (path == address) value = sample.toDouble();
        });
        restored.update(pose);
        QCOMPARE(value, 0.75);
    }

    void stoppingTrackingClearsPresenceOnceOnBothOutputs()
    {
        QUdpSocket receiver;
        QVERIFY(receiver.bind(QHostAddress::LocalHost, 0));
        QSettings settings;
        pxs::devices::Devices devices(loop);
        pxs::devices::Endpoint endpoint;
        endpoint.host = "127.0.0.1";
        endpoint.port = receiver.localPort();
        pxs::devices::Device output;
        output.name = "OSC output";
        output.patches = {{devices.addEndpoint(endpoint)}};
        const auto id = devices.add(output);
        QVERIFY(id);
        settings.setValue("devices/registry", QJsonDocument(devices.toJson()).toJson(QJsonDocument::Compact));
        settings.setValue("signals/face/present/send", true);
        SignalPanel panel(loop);
        QList<bool> state;
        panel.setSignalFired([&](const QString &address, const QVariant &value) {
            if (address == "/face/present") state.append(value.toBool());
        });
        panel.update(frame(0.5));
        panel.clearTracking();
        panel.clearTracking();
        QCOMPARE(state, (QList<bool>{true, false}));
        QTRY_VERIFY(receiver.hasPendingDatagrams());
        QCOMPARE(receiver.receiveDatagram().data(), encodeDatagram({"/face/present", "T", {}}));
        QTRY_VERIFY(receiver.hasPendingDatagrams());
        QCOMPARE(receiver.receiveDatagram().data(), encodeDatagram({"/face/present", "F", {}}));
        QVERIFY(!receiver.hasPendingDatagrams());
    }

    void trackingPublisherMatchesReplay()
    {
        TrackingPublisher desktop, replay;
        const auto result = frame(0.625);
        const auto samples = signalsFor(result);
        for (auto it = samples.cbegin(); it != samples.cend(); ++it) {
            QVERIFY(desktop.declare(it.key()));
            QVERIFY(!desktop.declare(it.key()));
            desktop.publish(it.key(), it.value());
        }
        replay.publishFrame(result);
        using pxs::core::oscquery::describeJson;
        QVERIFY(describeJson(desktop.tree) == describeJson(replay.tree));
        int notifications = 0;
        desktop.tree.addObserver([&](const auto &, const auto &) { ++notifications; });
        desktop.publish("/face/present", 1);
        QCOMPARE(notifications, 0);
        desktop.publish("/face/present", 0);
        QCOMPARE(notifications, 1);
        QVERIFY(!desktop.tree.find("/face/present")->get().front().truthy());
        QVERIFY(desktop.tree.find("/face/jawOpen")->type == "f");
        QVERIFY(desktop.declare("/hands/count"));
        QVERIFY(desktop.tree.find("/hands/count")->type == "i");
    }

    void copiedFilterOwnsItsCurveAfterReconfiguration()
    {
        SignalFilter original;
        original.setChain({InteractionStage::made(InteractionFilter::Curve)});
        const double expected = original.step(0.375, .033);
        auto copy = original;
        original.setChain({});
        auto moved = std::move(copy);
        QCOMPARE(moved.step(0.375, .033), expected);
    }

    void theTraceEndsWhereTheChainEnds()
    {
        SignalFilter filter;
        filter.setChain(slowChain());
        filter.setTraced(true);
        double out = 0;
        for (int i = 0; i < 25; ++i) out = filter.step(i < 5 ? 0.0 : 1.0, .033);
        QCOMPARE(filter.afterEach().size(), size_t(2));
        QVERIFY(std::abs(filter.afterEach().back() - out) < 1e-9); // the last bar is what is sent
        filter.setChain({});
        QVERIFY(filter.afterEach().empty());
    }

    void aCurveAndAnEnvelopeAreDrawnInTheEditor()
    {
        const auto offered = filtersOffered("/face/jawOpen");
        QVERIFY(std::find(offered.begin(), offered.end(), InteractionFilter::Curve) != offered.end());
        QVERIFY(std::find(offered.begin(), offered.end(), InteractionFilter::Envelope) != offered.end());
        SignalPanel panel(loop);
        panel.resize(900, 700);
        panel.show();
        panel.update(frame(0.0)); // the signal is there
        panel.selectSignal("/face/jawOpen");
        panel.setChainOf("/face/jawOpen", {InteractionStage::made(InteractionFilter::Curve), InteractionStage::made(InteractionFilter::Envelope)});
        auto *editor = panel.findChild<pxs::filterview::FilterEditor *>();
        QVERIFY(editor);
        // The cards are folded: unfold them
        for (auto *fold : editor->findChildren<QToolButton *>())
            if (fold->arrowType() == Qt::RightArrow) fold->click();
        QTest::qWait(50);
        QVERIFY(editor->findChild<QWidget *>("filterCurve0")); // the drawn curve
        QVERIFY(editor->findChild<QWidget *>("adsrCurve"));    // the envelope in the hand
    }

    void filtersAreReorderedByDragging()
    {
        SignalPanel panel(loop);
        panel.resize(900, 700);
        panel.show();
        panel.update(frame(0.0));
        panel.selectSignal("/face/jawOpen");
        FilterChain three = slowChain();
        three.push_back(InteractionStage::made(InteractionFilter::Threshold));
        panel.setChainOf("/face/jawOpen", three);
        auto *editor = panel.findChild<pxs::filterview::FilterEditor *>();
        auto *list = editor->findChild<QListWidget *>();
        QVERIFY(list && list->count() == 3);
        QTest::qWait(50);
        const auto order = [&] {
            QStringList names;
            for (const auto &stage : panel.chainOf("/face/jawOpen")) names << QString::fromStdString(pxs::core::interaction::stageName(stage));
            return names;
        };
        const QStringList before = order();
        QCOMPARE(before.size(), 3);
        // The drag itself needs a real mouse (the drag of the platform under test does not start from synthetic events), so the
        // list is asked for what a drop gives: the first card moved to the end
        auto *cards = dynamic_cast<pxs::ChainCardList *>(list);
        QVERIFY(cards && cards->moveCard);
        cards->moveCard(0, 2);
        QTest::qWait(300);
        const QStringList after = order();
        QCOMPARE(after.size(), 3);
        QCOMPARE(after.last(), before.first()); // the first filter went to the end
        QCOMPARE(after.first(), before[1]);
        // And the last one back to the top; the cards are rebuilt in their new order, with their bars
        list = editor->findChild<QListWidget *>();
        cards = dynamic_cast<pxs::ChainCardList *>(list);
        QVERIFY(cards && cards->moveCard);
        cards->moveCard(2, 0);
        QTest::qWait(300);
        QCOMPARE(order(), before);
        QCOMPARE(list->count(), 3);
        QCOMPARE(editor->findChildren<QProgressBar *>("signalValue").size(), 1); // the signal in
        QCOMPARE(editor->findChildren<QProgressBar *>("filterLevel").size(), 3); // one under each filter
    }

    void aBarOverTheFirstFilterAndOneUnderEach()
    {
        SignalPanel panel(loop);
        panel.resize(900, 600);
        panel.show();
        panel.update(frame(0.0));
        panel.selectSignal("/face/jawOpen");
        auto *editor = panel.findChild<pxs::filterview::FilterEditor *>();
        QVERIFY(editor);
        // The signal alone: its bar, and no filter yet
        auto bars = [&] {
            QList<QProgressBar *> shown;
            for (const char *name : {"signalValue", "filterLevel"})
                for (auto *bar : editor->findChildren<QProgressBar *>(name))
                    if (bar->isVisibleTo(editor)) shown << bar;
            return shown;
        };
        QCOMPARE(bars().size(), 1);
        auto gain = InteractionStage::made(InteractionFilter::Math);
        gain.op = MathOp::Multiply;
        gain.a = 0.5;
        panel.setChainOf("/face/jawOpen", {gain});
        panel.update(frame(1.0));
        const auto all = bars();
        QCOMPARE(all.size(), 2);
        QCOMPARE(all[0]->format(), QString("1.000"));
        QCOMPARE(all[0]->value(), 1000);
        QCOMPARE(all[1]->format(), QString("0.500"));
        QCOMPARE(all[1]->value(), 500);
    }

    void theTableKeepsTheSignalAndShowsTheFilteredOne()
    {
        SignalPanel panel(loop);
        panel.resize(900, 600);
        panel.show();
        panel.update(frame(0.0));
        panel.setChainOf("/face/jawOpen", slowChain());
        for (int i = 0; i < 12; ++i) {
            panel.update(frame(1.0));
            QTest::qWait(8);
        }
        // The fill of the bar is the signal as it comes in (1.000); the text is what is sent, and it has not got there
        auto *table = panel.findChild<QTreeWidget *>();
        QVERIFY(table);
        QProgressBar *meter = nullptr;
        for (auto *bar : panel.findChildren<QProgressBar *>("signalValue"))
            if (bar->isVisibleTo(&panel) && bar->value() == bar->maximum()) meter = bar;
        QVERIFY(meter);
        QVERIFY(meter->format() != QString("1.000") && meter->format() != QString("—"));
        if (!qEnvironmentVariable("MPOSC_SHOT").isEmpty()) {
                for (auto *box : panel.findChildren<QCheckBox *>()) box->setChecked(true);
            panel.selectSignal("/face/jawOpen");
            for (int i = 0; i < 30; ++i) {
                panel.update(frame(0.5 + 0.5 * std::sin(i / 3.0)));
                QTest::qWait(10);
            }
            panel.grab().save(qEnvironmentVariable("MPOSC_SHOT"));
        }
    }

    void anEnabledSignalGoesToEveryOscOutputAtItsOwnAddress()
    {
        QUdpSocket first, second, inputOnly;
        QVERIFY(first.bind(QHostAddress::LocalHost, 0));
        QVERIFY(second.bind(QHostAddress::LocalHost, 0));
        QVERIFY(inputOnly.bind(QHostAddress::LocalHost, 0));

        pxs::devices::Devices devices(loop);
        const auto addDevice = [&devices](const QUdpSocket &socket, pxs::devices::Direction direction) {
            pxs::devices::Endpoint endpoint;
            endpoint.host = "127.0.0.1";
            endpoint.port = socket.localPort();
            pxs::devices::Device device;
            device.name = "OSC device";
            device.patches = {{devices.addEndpoint(endpoint), direction}};
            return devices.add(device);
        };
        QVERIFY(addDevice(first, pxs::devices::Direction::Out));
        QVERIFY(addDevice(second, pxs::devices::Direction::Out));
        QVERIFY(addDevice(inputOnly, pxs::devices::Direction::In));
        QSettings settings;
        settings.setValue("devices/registry", QJsonDocument(devices.toJson()).toJson(QJsonDocument::Compact));
        settings.setValue("signals/face/jawOpen/send", true);
        settings.setValue("osc/send", false); // a disabled master in an older setup does not block the signal

        SignalPanel panel(loop);
        panel.update(frame(0.75));
        for (auto *receiver : {&first, &second}) {
            QTRY_VERIFY(receiver->hasPendingDatagrams());
            QCOMPARE(receiver->receiveDatagram().data(), encodeDatagram({"/face/jawOpen", "f", {0.75f}}));
            QVERIFY(!receiver->hasPendingDatagrams());
        }
        QVERIFY(!inputOnly.hasPendingDatagrams());

        QCheckBox *send = nullptr;
        for (auto *button : panel.findChildren<QCheckBox *>())
            if (button->accessibleName() == "Send /face/jawOpen") send = button;
        QVERIFY(send);
        send->setChecked(false);
        for (auto *receiver : {&first, &second}) {
            QTRY_VERIFY(receiver->hasPendingDatagrams());
            QCOMPARE(receiver->receiveDatagram().data(), encodeDatagram({"/face/jawOpen", "f", {0.0f}}));
            QVERIFY(!receiver->hasPendingDatagrams());
        }
    }

    void aCameraPluggedInLaterIsListedAndChosenWhenItIsTheWantedOne()
    {
        QComboBox choice;
        listCameras(&choice, {}, "stage");
        QCOMPARE(choice.count(), 0);
        listCameras(&choice, {{"desk", "Desk"}}, "stage");
        QCOMPARE(choice.currentText(), QString("Desk"));
        listCameras(&choice, {{"new", "New"}, {"desk", "Desk"}}, "stage"); // another one leaves the one shown
        QCOMPARE(choice.currentText(), QString("Desk"));
        listCameras(&choice, {{"new", "New"}, {"desk", "Desk"}, {"stage", "Stage"}}, "stage");
        QCOMPARE(choice.currentText(), QString("Stage"));
        listCameras(&choice, {{"new", "New"}}, "stage");
        QCOMPARE(choice.currentText(), QString("New"));
    }

    void whatAControlIsForIsSaidInTheStatusBar()
    {
        QLabel label;
        label.resize(400, 20);
        HoverHints::install(&label);
        QPushButton button("Go");
        button.setToolTip("Starts the thing");
        button.show();
        QEnterEvent enter(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
        QCoreApplication::sendEvent(&button, &enter);
        QCOMPARE(label.text(), QString("Starts the thing"));
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(&button, &leave);
        QVERIFY(label.text().isEmpty());
        // The pop-up is not shown
        QHelpEvent help(QEvent::ToolTip, QPoint(1, 1), button.mapToGlobal(QPoint(1, 1)));
        QCoreApplication::sendEvent(&button, &help);
        QVERIFY(!QToolTip::isVisible());
    }
};

QTEST_MAIN(UiTest)
#include "ui_test.moc"

#pragma once

#include "Signals.h"

#include <QJsonObject>
#include <QRectF>
#include <QSet>

class QPainter;

struct TrackingOverlayOptions {
    enum HandSide { Both, Left, Right };
    HandSide hands = Both;
    int confidence = 0;
    int poseVisibility = 45;
    int strokeScale = 100;
    int pointScale = 100;
    QSet<QString> hiddenLandmarks;
    bool handLabels = true;
    bool handConfidence = true;
};

void drawTrackingOverlay(QPainter &painter, const QRectF &area, const QJsonObject &result, bool mirror,
                         const TrackingOverlayOptions &options);

void highlightTrackedLandmark(QPainter &painter, const QRectF &area, const QJsonObject &result, bool mirror,
                              const TrackingOverlayOptions &options, LandmarkRef landmark);

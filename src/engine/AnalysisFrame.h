#pragma once
#include "DetectionOptions.h"
#include <QImage>
#include <algorithm>

inline QByteArray detectionPacket(const DetectionOptions &options)
{
    return QByteArray::number(options.confidence, 'g', 9) + ' ' + QByteArray::number(options.tracking, 'g', 9) + ' ' + QByteArray::number(options.hands);
}

inline QImage analysisFrame(QImage frame, int edge)
{
    if (edge > 0 && std::max(frame.width(), frame.height()) > edge)
        frame = frame.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return frame.convertToFormat(QImage::Format_RGBA8888);
}

inline QByteArray frameHeader(const QImage &frame, int mask, const QByteArray &options, int generation)
{
    return QByteArray::number(frame.width()) + ' ' + QByteArray::number(frame.height()) +
           ' ' + QByteArray::number(mask) + ' ' + options + ' ' + QByteArray::number(generation);
}

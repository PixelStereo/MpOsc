#include "Signals.h"

#include <QJsonArray>
#include <QtMath>
#include <cmath>
#include <array>

namespace {
// MediaPipe PoseLandmark order. The index is shared by the signal addresses and preview.
constexpr std::array poseLandmarks{
    "nose", "left/eye/inner", "left/eye", "left/eye/outer", "right/eye/inner", "right/eye", "right/eye/outer",
    "left/ear", "right/ear", "left/mouth/corner", "right/mouth/corner", "left/shoulder", "right/shoulder",
    "left/elbow", "right/elbow", "left/wrist", "right/wrist", "left/pinky", "right/pinky", "left/index",
    "right/index", "left/thumb", "right/thumb", "left/hip", "right/hip", "left/knee", "right/knee",
    "left/ankle", "right/ankle", "left/heel", "right/heel", "left/toe", "right/toe",
};
const auto posePrefix = QLatin1String("/body/");
const auto facePosition = QLatin1String("/face/position");
const auto leftWrist = QLatin1String("/hands/left/wrist");
const auto rightWrist = QLatin1String("/hands/right/wrist");

QStringView bodyLandmarkName(const QString &address)
{
    if (!address.startsWith(posePrefix) || address.size() <= posePrefix.size() + 2 ||
        address.at(address.size() - 2) != '/' || !QStringLiteral("xyz").contains(address.back()))
        return {};
    return QStringView(address).sliced(posePrefix.size(), address.size() - posePrefix.size() - 2);
}

void addHeadRotation(const QJsonArray &matrix, QMap<QString, double> &values)
{
    if (matrix.size() != 16) return;
    double r[3][3];
    // The worker sends a row-major transform. Normalize its basis vectors to remove scale.
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            const auto value = matrix.at(row * 4 + column);
            if (!value.isDouble() || !std::isfinite(value.toDouble())) return;
            r[row][column] = value.toDouble();
        }
        const auto length = std::hypot(r[0][column], r[1][column], r[2][column]);
        if (length <= 1e-9) return;
        for (int row = 0; row < 3; ++row) r[row][column] /= length;
    }

    // Decompose R = Ry(yaw) * Rx(pitch) * Rz(roll). At the singularity use zero roll.
    const double cosPitch = std::hypot(r[0][2], r[2][2]);
    const double pitch = std::atan2(-r[1][2], cosPitch);
    const bool singular = cosPitch < 1e-6;
    const double yaw = singular ? std::atan2(-r[2][0], r[0][0]) : std::atan2(r[0][2], r[2][2]);
    const double roll = singular ? 0.0 : std::atan2(r[1][0], r[1][1]);
    values["/face/head/yaw"] = qRadiansToDegrees(yaw);
    values["/face/head/pitch"] = qRadiansToDegrees(pitch);
    values["/face/head/roll"] = qRadiansToDegrees(roll);
}

int bodyLandmarkIndex(const QString &address)
{
    const auto name = bodyLandmarkName(address);
    if (name.isEmpty()) return -1;
    for (size_t i = 0; i < poseLandmarks.size(); ++i)
        if (name == QLatin1String(poseLandmarks[i])) return static_cast<int>(i);
    return -1;
}

} // namespace

std::optional<LandmarkRef> landmarkForSignal(const QString &address)
{
    if (const int index = bodyLandmarkIndex(address); index >= 0)
        return LandmarkRef{LandmarkGroup::Body, index};
    if (!address.endsWith("/x") && !address.endsWith("/y")) return std::nullopt;
    const auto path = QStringView(address).chopped(2);
    if (path == facePosition) return LandmarkRef{LandmarkGroup::Face, faceNoseIndex};
    if (path == leftWrist) return LandmarkRef{LandmarkGroup::LeftHand, handWristIndex};
    if (path == rightWrist) return LandmarkRef{LandmarkGroup::RightHand, handWristIndex};
    return std::nullopt;
}

QString landmarkPath(LandmarkRef landmark)
{
    switch (landmark.group) {
    case LandmarkGroup::Body:
        if (landmark.index >= 0 && landmark.index < int(poseLandmarks.size()))
            return posePrefix + QLatin1String(poseLandmarks[landmark.index]);
        break;
    case LandmarkGroup::Face:
        if (landmark.index == faceNoseIndex) return facePosition.toString();
        break;
    case LandmarkGroup::LeftHand:
        if (landmark.index == handWristIndex) return leftWrist.toString();
        break;
    case LandmarkGroup::RightHand:
        if (landmark.index == handWristIndex) return rightWrist.toString();
        break;
    }
    return {};
}

QStringList signalLandmarkPaths()
{
    QStringList paths{facePosition.toString(), leftWrist.toString(), rightWrist.toString()};
    for (const auto *name : poseLandmarks) paths.append(posePrefix + QLatin1String(name));
    return paths;
}

QString bodyLandmarkLabel(const QString &address)
{
    if (bodyLandmarkIndex(address) < 0) return {};
    const auto label = bodyLandmarkName(address).toString().replace('/', ' ');
    return label + QStringLiteral(" · ") + address.back();
}

QMap<QString, double> signalsFor(const QJsonObject &frame)
{
    QMap<QString, double> values;
    const auto face = frame.value("face").toArray();
    if (frame.contains("face")) values["/face/present"] = !face.isEmpty();
    if (!face.isEmpty()) {
        const auto detection = face.first().toObject();
        addHeadRotation(detection.value("matrix").toArray(), values);
        const auto expressions = detection.value("expressions").toObject();
        for (auto i = expressions.begin(); i != expressions.end(); ++i)
            values["/face/" + i.key()] = i.value().toDouble();
        const auto points = detection.value("points").toArray();
        if (points.size() > faceNoseIndex) {
            const auto nose = points.at(faceNoseIndex).toArray();
            values[facePosition + "/x"] = nose.at(0).toDouble();
            values[facePosition + "/y"] = nose.at(1).toDouble();
        }
    }
    const auto hands = frame.value("hands").toArray();
    if (frame.contains("hands")) {
        values["/hands/count"] = hands.size();
        for (const auto *side : {"left", "right"}) values[QString("/hands/%1/present").arg(side)] = 0;
    }
    for (const auto &entry : hands) {
        const auto hand = entry.toObject();
        const auto prefix = hand.value("right").toBool() ? QString("/hands/right/") : QString("/hands/left/");
        values[prefix + "present"] = 1;
        values[prefix + "confidence"] = hand.value("score").toDouble();
        const auto points = hand.value("points").toArray();
        if (points.size() >= 9) {
            const auto wrist = points.at(handWristIndex).toArray(), thumb = points.at(4).toArray(), finger = points.at(8).toArray();
            values[prefix + "wrist/x"] = wrist.at(0).toDouble();
            values[prefix + "wrist/y"] = wrist.at(1).toDouble();
            values[prefix + "pinch"] = std::clamp(1 - 6 * std::hypot(thumb.at(0).toDouble() - finger.at(0).toDouble(),
                                                                    thumb.at(1).toDouble() - finger.at(1).toDouble()), 0.0, 1.0);
        }
        for (const auto *gesture : {"Closed_Fist", "Open_Palm", "Pointing_Up", "Thumb_Up", "Thumb_Down", "Victory", "ILoveYou"})
            values[prefix + "gesture/" + QString::fromLatin1(gesture).toLower()] = hand.value("gesture").toString() == QLatin1String(gesture);
    }
    const auto poses = frame.value("pose").toArray();
    if (frame.contains("pose")) values["/body/present"] = !poses.isEmpty();
    if (!poses.isEmpty()) {
        const auto points = poses.first().toObject().value("points").toArray();
        for (int i = 0; i < points.size() && i < int(poseLandmarks.size()); ++i) {
            const auto point = points.at(i).toArray();
            for (int axis = 0; axis < point.size() && axis < 3; ++axis)
                if (point.at(axis).isDouble())
                    values[posePrefix + QLatin1String(poseLandmarks[i]) + '/' + QLatin1Char("xyz"[axis])] = point.at(axis).toDouble();
        }
    }
    return values;
}

SignalType signalType(const QString &address)
{
    if (address == QLatin1String("/hands/count")) return SignalType::Int;
    if (address.endsWith(QLatin1String("/present")) || address.contains(QLatin1String("/gesture/"))) return SignalType::Bool;
    return SignalType::Float;
}

QString signalTypeTag(SignalType type)
{
    return type == SignalType::Bool ? QStringLiteral("T") : type == SignalType::Int ? QStringLiteral("i") : QStringLiteral("f");
}

#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <optional>

enum class LandmarkGroup { Body, Face, LeftHand, RightHand };

struct LandmarkRef {
    LandmarkGroup group;
    int index;
};

inline constexpr int faceNoseIndex = 1;
inline constexpr int handWristIndex = 0;

std::optional<LandmarkRef> landmarkForSignal(const QString &address);
QString landmarkPath(LandmarkRef landmark);
QStringList signalLandmarkPaths();
QString bodyLandmarkLabel(const QString &address);

// OSC signals (address -> value) derived from one MediaPipe result.
QMap<QString, double> signalsFor(const QJsonObject &frame);

// What a signal is, as MediaPipe gives it: a switch (a hand or a body is there; a gesture is the one recognized: a category, so on or off),
// a count (the hands seen), or a measure (0 to 1, degrees…). It is its type in the OSC namespace and on the wire: "T"/"F", "i", "f"
enum class SignalType { Float, Int, Bool };
SignalType signalType(const QString &address);
QString signalTypeTag(SignalType type); // the OSC type tag of the namespace ("f", "i", "T")

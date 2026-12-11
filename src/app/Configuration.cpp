#include "Configuration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRectF>
#include <QSaveFile>
#include <QSettings>
#include <limits>

namespace mposc {
namespace {

constexpr int version = 2;
enum class Kind { Boolean, Integer, Text, Bytes, Rectangle };

struct Field {
    const char *name;
    Kind kind;
};

constexpr Field videoFields[] = {
    {"inputMode", Kind::Text}, {"cameraId", Kind::Bytes}, {"cameraQuality", Kind::Integer},
    {"trackingMask", Kind::Integer}, {"sharedFlip", Kind::Boolean}, {"minDetection", Kind::Integer},
    {"minTracking", Kind::Integer}, {"maxHands", Kind::Integer}, {"analysisEdge", Kind::Integer},
    {"roi", Kind::Rectangle},
};
constexpr Field sourceFields[] = {
    {"active", Kind::Boolean}, {"file", Kind::Text}, {"positionMs", Kind::Integer},
    {"senderId", Kind::Text}, {"senderName", Kind::Text},
};
constexpr Field overlayFields[] = {
    {"confidence", Kind::Integer}, {"poseVisibility", Kind::Integer}, {"strokeScale", Kind::Integer},
    {"pointScale", Kind::Integer}, {"hands", Kind::Integer}, {"handLabels", Kind::Boolean},
    {"handConfidence", Kind::Boolean},
};
constexpr const char *outputNames[] = {"syphon", "spout", "omt"};
constexpr Field outputFields[] = {
    {"enabled", Kind::Boolean}, {"videoOpacity", Kind::Integer}, {"landmarkOpacity", Kind::Integer},
};
constexpr Field windowFields[] = {
    {"search", Kind::Text}, {"filters", Kind::Boolean}, {"mirror", Kind::Boolean}, {"landmarks", Kind::Boolean},
    {"geometry", Kind::Bytes}, {"split", Kind::Bytes},
};
constexpr Field oscFields[] = {{"muted", Kind::Boolean}};
constexpr Field signalFields[] = {{"send", Kind::Boolean}, {"pinned", Kind::Boolean}};

bool addressKey(const QString &path)
{
    return path.startsWith('/') && !path.endsWith('/') && !path.contains("//") &&
           !path.startsWith("/body/landmark/");
}

QJsonValue encodeValue(const QVariant &value, Kind kind)
{
    switch (kind) {
    case Kind::Boolean: return value.toBool();
    case Kind::Integer: return QJsonValue(value.toLongLong());
    case Kind::Text: return value.toString();
    case Kind::Bytes: return QString::fromLatin1(value.toByteArray().toBase64());
    case Kind::Rectangle: {
        const auto roi = value.toRectF();
        return QJsonObject{{"x", roi.x()}, {"y", roi.y()}, {"width", roi.width()}, {"height", roi.height()}};
    }
    }
    return {};
}

QVariant decodeValue(const QJsonValue &value, Kind kind)
{
    switch (kind) {
    case Kind::Boolean: return value.isBool() ? QVariant(value.toBool()) : QVariant();
    case Kind::Integer: {
        constexpr auto invalid = std::numeric_limits<qint64>::min();
        const auto number = value.toInteger(invalid);
        return number == invalid ? QVariant() : QVariant(number);
    }
    case Kind::Text: return value.isString() ? QVariant(value.toString()) : QVariant();
    case Kind::Bytes: {
        if (!value.isString()) return {};
        const auto decoded = QByteArray::fromBase64Encoding(value.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        return decoded ? QVariant(*decoded) : QVariant();
    }
    case Kind::Rectangle: {
        const auto roi = value.toObject();
        for (const auto *key : {"x", "y", "width", "height"})
            if (!roi.value(key).isDouble()) return {};
        const QRectF rect(roi.value("x").toDouble(), roi.value("y").toDouble(),
                          roi.value("width").toDouble(), roi.value("height").toDouble());
        return rect.isValid() && QRectF(0, 0, 1, 1).intersects(rect) ? QVariant(rect) : QVariant();
    }
    }
    return {};
}

template <std::size_t N>
QJsonObject section(const QSettings &settings, const QString &prefix, const Field (&fields)[N])
{
    QJsonObject object;
    for (const auto &field : fields) {
        const auto key = prefix + field.name;
        if (settings.contains(key)) object.insert(field.name, encodeValue(settings.value(key), field.kind));
    }
    return object;
}

template <std::size_t N>
bool readSection(const QJsonObject &object, const QString &prefix, const Field (&fields)[N],
                 QVariantMap &settings, QString &error)
{
    for (const auto &field : fields) {
        const auto value = object.value(field.name);
        if (value.isUndefined()) continue;
        const auto key = prefix + field.name;
        const auto decoded = decodeValue(value, field.kind);
        if (!decoded.isValid()) {
            error = QStringLiteral("Invalid value for %1.").arg(key);
            return false;
        }
        settings.insert(key, decoded);
    }
    return true;
}

QJsonObject snapshot(const QSettings &settings, const QString &projectFile = {})
{
    auto window = section(settings, "window/", windowFields);
    QJsonObject collapsed, signalObjects, draw, outputs;
    const auto keys = settings.allKeys();
    for (const auto &key : keys) {
        if (key.startsWith("window/collapsed/")) {
            collapsed.insert(key.mid(16), settings.value(key).toBool());
            continue;
        }
        if (key.startsWith("draw/")) {
            if (!settings.value(key).toBool() && addressKey(key.mid(4))) draw.insert(key.mid(4), false);
            continue;
        }
        if (!key.startsWith("signals/")) continue;
        const auto path = key.mid(7, key.lastIndexOf('/') - 7);
        if (!addressKey(path) || signalObjects.contains(path)) continue;
        const auto prefix = "signals" + path + '/';
        QJsonObject signal;
        for (const auto &field : signalFields)
            if (settings.value(prefix + field.name).toBool()) signal.insert(field.name, true);
        const auto filters = QJsonDocument::fromJson(settings.value(prefix + "filters").toString().toUtf8());
        const auto stages = filters.object().value("filters").toArray();
        if (!stages.isEmpty()) signal.insert("filters", stages);
        if (!signal.isEmpty()) signalObjects.insert(path, signal);
    }
    window.insert("collapsed", collapsed);
    auto source = section(settings, "source/", sourceFields);
    const auto movie = source.value("file").toString();
    if (!movie.isEmpty() && !projectFile.isEmpty()) source.insert("file", projectVideoPath(projectFile, movie));
    for (const auto *name : outputNames) {
        const auto output = section(settings, QStringLiteral("output/") + name + '/', outputFields);
        if (!output.isEmpty()) outputs.insert(name, output);
    }
    const auto devices = QJsonDocument::fromJson(settings.value("devices/registry").toByteArray()).object();
    return {{"format", "mposc"}, {"version", version}, {"video", section(settings, "video/", videoFields)},
            {"source", source}, {"window", window}, {"overlay", section(settings, "overlay/", overlayFields)},
            {"outputs", outputs}, {"signals", signalObjects}, {"draw", draw},
            {"osc", section(settings, "osc/", oscFields)}, {"devices", devices}};
}

std::optional<QVariantMap> readSnapshot(const QJsonObject &root, QString &error)
{
    if (root.value("format").toString() != "mposc" || root.value("version").toInteger() != version) {
        error = QStringLiteral("This file is not a supported MpOsc configuration.");
        return std::nullopt;
    }
    for (const auto *key : {"video", "source", "window", "overlay", "outputs", "signals", "draw", "osc", "devices"})
        if (root.contains(key) && !root.value(key).isObject()) {
            error = QStringLiteral("Expected an object for %1.").arg(QString::fromLatin1(key));
            return std::nullopt;
        }
    QVariantMap settings;
    const auto window = root.value("window").toObject();
    if (!readSection(root.value("video").toObject(), "video/", videoFields, settings, error) ||
        !readSection(window, "window/", windowFields, settings, error) ||
        !readSection(root.value("source").toObject(), "source/", sourceFields, settings, error) ||
        !readSection(root.value("overlay").toObject(), "overlay/", overlayFields, settings, error) ||
        !readSection(root.value("osc").toObject(), "osc/", oscFields, settings, error)) return std::nullopt;

    const auto outputs = root.value("outputs").toObject();
    for (const auto *name : outputNames) {
        const auto output = outputs.value(name);
        if (output.isUndefined()) continue;
        if (!output.isObject()) {
            error = QStringLiteral("Invalid %1 output.").arg(QString::fromLatin1(name));
            return std::nullopt;
        }
        if (!readSection(output.toObject(), QStringLiteral("output/") + name + '/', outputFields, settings, error))
            return std::nullopt;
    }
    const auto draw = root.value("draw").toObject();
    for (auto i = draw.begin(); i != draw.end(); ++i) {
        if (!addressKey(i.key()) || !i.value().isBool()) {
            error = QStringLiteral("Invalid drawing setting for %1.").arg(i.key());
            return std::nullopt;
        }
        if (!i.value().toBool()) settings.insert("draw" + i.key(), false);
    }

    const auto collapsed = window.value("collapsed");
    if (!collapsed.isUndefined() && !collapsed.isObject()) {
        error = QStringLiteral("Invalid signal branch settings.");
        return std::nullopt;
    }
    const auto branches = collapsed.toObject();
    for (auto i = branches.begin(); i != branches.end(); ++i) {
        if (!addressKey(i.key()) || !i.value().isBool()) {
            error = QStringLiteral("Invalid signal branch %1.").arg(i.key());
            return std::nullopt;
        }
        settings.insert("window/collapsed" + i.key(), i.value().toBool());
    }

    const auto signalObjects = root.value("signals").toObject();
    for (auto i = signalObjects.begin(); i != signalObjects.end(); ++i) {
        if (!addressKey(i.key()) || !i.value().isObject()) {
            error = QStringLiteral("Invalid signal %1.").arg(i.key());
            return std::nullopt;
        }
        const auto prefix = "signals" + i.key() + '/';
        const auto signal = i.value().toObject();
        if (!readSection(signal, prefix, signalFields, settings, error)) return std::nullopt;
        for (const auto &field : signalFields)
            if (!settings.value(prefix + field.name).toBool()) settings.remove(prefix + field.name);
        const auto filters = signal.value("filters");
        if (filters.isUndefined()) continue;
        if (!filters.isArray()) {
            error = QStringLiteral("Invalid filters for %1.").arg(i.key());
            return std::nullopt;
        }
        for (const auto &stage : filters.toArray())
            if (!stage.isObject() || !stage.toObject().value("type").isString()) {
                error = QStringLiteral("Invalid filter stage for %1.").arg(i.key());
                return std::nullopt;
            }
        if (!filters.toArray().isEmpty())
            settings.insert(prefix + "filters", QString::fromUtf8(QJsonDocument(QJsonObject{{"filters", filters}}).toJson(QJsonDocument::Compact)));
    }
    const auto devices = root.value("devices").toObject();
    for (const auto *key : {"devices", "endpoints", "remembered_devices", "remembered_endpoints", "dmx_outputs"}) {
        const auto entries = devices.value(key);
        if (entries.isUndefined()) continue;
        if (!entries.isArray()) {
            error = QStringLiteral("Invalid device registry.");
            return std::nullopt;
        }
        for (const auto &item : entries.toArray())
            if (!item.isObject()) {
                error = QStringLiteral("Invalid device registry entry.");
                return std::nullopt;
            }
    }
    if (!devices.isEmpty())
        settings.insert("devices/registry", QJsonDocument(devices).toJson(QJsonDocument::Compact));
    return settings;
}

} // namespace

bool saveConfigurationFile(const QString &path, const QSettings &settings, QString &error)
{
    const auto bytes = QJsonDocument(snapshot(settings, path)).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

std::optional<QVariantMap> readConfigurationFile(const QString &path, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return std::nullopt;
    }
    auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        error = file.errorString();
        return std::nullopt;
    }
    if (bytes.startsWith("\xef\xbb\xbf")) bytes.remove(0, 3);
    const auto content = bytes.trimmed();
    if (content.startsWith('[') || content.startsWith(';') || content.startsWith('#')) {
        const QSettings legacy(path, QSettings::IniFormat);
        if (legacy.value("formatVersion").toInt() == 1 && legacy.status() == QSettings::NoError)
            return readSnapshot(snapshot(legacy), error);
    }
    QJsonParseError parseError;
    const auto json = QJsonDocument::fromJson(bytes, &parseError);
    if (!json.isObject()) {
        error = parseError.error == QJsonParseError::NoError ? QStringLiteral("Expected a JSON object.") : parseError.errorString();
        return std::nullopt;
    }
    return readSnapshot(json.object(), error);
}

QString projectVideoPath(const QString &projectFile, const QString &movieFile)
{
    const auto directory = QFileInfo(projectFile).absoluteDir();
    const auto relative = directory.relativeFilePath(movieFile);
    return relative == ".." || relative.startsWith("../") || QDir::isAbsolutePath(relative) ? movieFile : relative;
}

QString resolveVideoPath(const QString &projectFile, const QString &savedPath)
{
    if (savedPath.isEmpty()) return {};
    return QDir::cleanPath(QFileInfo(projectFile).absoluteDir().absoluteFilePath(savedPath));
}

void applyConfigurationSettings(QSettings &settings, const QVariantMap &configuration)
{
    for (const auto &field : videoFields) settings.remove(QStringLiteral("video/") + field.name);
    for (const auto &field : windowFields) settings.remove(QStringLiteral("window/") + field.name);
    for (const auto &group : {"window/collapsed", "source", "overlay", "output", "signals", "draw", "osc", "devices"}) settings.remove(group);
    for (auto i = configuration.cbegin(); i != configuration.cend(); ++i)
        settings.setValue(i.key(), i.value());
}

} // namespace mposc

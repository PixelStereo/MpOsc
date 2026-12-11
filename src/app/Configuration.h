#pragma once

#include <QString>
#include <QVariantMap>
#include <optional>

class QSettings;

namespace mposc {

bool saveConfigurationFile(const QString &path, const QSettings &settings, QString &error);
std::optional<QVariantMap> readConfigurationFile(const QString &path, QString &error);
QString projectVideoPath(const QString &projectFile, const QString &movieFile);
QString resolveVideoPath(const QString &projectFile, const QString &savedPath);
void applyConfigurationSettings(QSettings &settings, const QVariantMap &configuration);

} // namespace mposc

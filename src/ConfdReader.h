#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace ConfdReader {

// Returns the config files (<number>-<name>.conf) of the given directories in reading order
QStringList configFiles(const QStringList &dirs);

// Returns the "scope/group" a config file is restricted to, or an empty string
QString scopeGroup(const QString &file);

// Merges the config files in the given order and replaces placeholders. Files restricted to a
// scope group are only taken into account if that group is contained in groups. The file each
// value comes from is stored in sourceMap.
QVariantMap mergeFiles(const QStringList &files, const QStringList &groups,
                       QMap<QString, QString> &sourceMap);

} // namespace ConfdReader

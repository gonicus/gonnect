#include "ConfdReader.h"

#include <QDir>
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>
#include <iterator>

namespace {

QString replacePlaceholders(const QString &settingsStringValue, const QVariantMap &resolved)
{
    static const QRegularExpression envPlaceholder(R"(%ENV\[([a-zA-Z][A-Za-z0-9_]*)\]%)");
    static const QRegularExpression cfgPlaceholder(R"(%CFG\[([A-Za-z0-9_/.\-]+)\]%)");

    QString str = settingsStringValue;

    // Iterate backwards because replacements would change match positions
    auto envIt = envPlaceholder.globalMatch(str);
    QList<QRegularExpressionMatch> envList;
    while (envIt.hasNext()) {
        envList.append(envIt.next());
    }
    for (qsizetype i = envList.size() - 1; i >= 0; --i) {
        const auto envMatch = envList.at(i);
        const auto value = qEnvironmentVariable(qUtf8Printable(envMatch.captured(1)));
        str.replace(envMatch.capturedStart(0), envMatch.capturedLength(0), value);
    }

    auto cfgIt = cfgPlaceholder.globalMatch(str);
    QList<QRegularExpressionMatch> cfgList;
    while (cfgIt.hasNext()) {
        cfgList.append(cfgIt.next());
    }
    for (qsizetype i = cfgList.size() - 1; i >= 0; --i) {
        const auto cfgMatch = cfgList.at(i);
        str.replace(cfgMatch.capturedStart(0), cfgMatch.capturedLength(0),
                    resolved.value(cfgMatch.captured(1)).toString());
    }

    return str;
}

} // namespace

namespace ConfdReader {

QStringList configFiles(const QStringList &dirs)
{
    static const QRegularExpression configFileName(R"(\d+-[a-zA-Z0-9_-]+\.conf$)");

    QStringList entries;

    for (const auto &dirPath : std::as_const(dirs)) {
        const QDir dir(dirPath);
        const auto files = dir.entryList(QDir::Files | QDir::Readable, QDir::Name);

        for (const auto &file : files) {
            const auto path = dir.absoluteFilePath(file);
            if (configFileName.match(path).hasMatch()) {
                entries += path;
            }
        }
    }

    return entries;
}

QString scopeGroup(const QString &file)
{
    const QSettings settings(file, QSettings::IniFormat);
    return settings.value("scope/group").toString();
}

QVariantMap mergeFiles(const QStringList &files, const QStringList &groups,
                       QMap<QString, QString> &sourceMap)
{
    QVariantMap resolved;

    auto insert = [&resolved, &sourceMap](const QString key, const QVariant value,
                                          const QString file) mutable {
        sourceMap.insert(key, file);
        resolved.insert(key, value);
    };

    for (const auto &file : files) {
        const QSettings tmpSettings(file, QSettings::IniFormat);

        // Check if the configuration snippet is relevant to us
        const QString onlyForGroup = tmpSettings.value("scope/group").toString();
        if (!onlyForGroup.isEmpty() && !groups.contains(onlyForGroup)) {
            continue;
        }

        // Copy over all keys, overwriting older values if desired
        const QStringList keys = tmpSettings.allKeys();

        for (const auto &key : keys) {
            if (key.startsWith("scope/")) {
                continue;
            }

            const QVariant settingsValue = tmpSettings.value(key);

            if (settingsValue.userType() == QMetaType::QStringList) {
                QStringList newList;
                const QStringList strings = settingsValue.toStringList();
                newList.reserve(strings.length());
                std::ranges::transform(
                        strings, std::back_inserter(newList),
                        [&resolved](const QString &s) { return replacePlaceholders(s, resolved); });

                insert(key, newList, file);

            } else if (settingsValue.userType() == QMetaType::QString) {
                insert(key, replacePlaceholders(settingsValue.toString(), resolved), file);
            } else {
                insert(key, settingsValue, file);
            }
        }
    }

    return resolved;
}

} // namespace ConfdReader

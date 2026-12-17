#include <QDir>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QLoggingCategory>
#include <QCryptographicHash>
#include <QMutex>

#ifdef Q_OS_WINDOWS
static constexpr const char *NULL_DEVICE_NAME = "nul";
#else
#  include <unistd.h>
#  include <grp.h>
static constexpr const char *NULL_DEVICE_NAME = "/dev/null";
#endif

#include "ReadOnlyConfdSettings.h"
#include "ConfdReader.h"
#include "ConfigValidator.h"

Q_LOGGING_CATEGORY(lcReadOnlySettings, "gonnect.app.settings")

namespace {

#ifdef Q_OS_LINUX
QString gidToName(gid_t gid)
{
    struct group *g;
    g = getgrgid(gid);

    if (g == NULL) {
        return "";
    }

    return g->gr_name;
}

QStringList getUserGroups()
{
    QStringList res;

    auto groupCount = getgroups(0, nullptr);

    std::vector<gid_t> gidList(groupCount);
    if (groupCount > 0) {
        groupCount = getgroups(gidList.size(), &gidList[0]);
    }

    for (auto i = 0; i < groupCount; ++i) {
        const QString groupName = gidToName(gidList[i]);
        if (!groupName.isEmpty()) {
            res.push_back(groupName);
        }
    }

    return res;
};
#endif

QStringList defaultConfdDirs()
{
    QStringList dirs;
    if (qEnvironmentVariable("container") == "flatpak") {
        dirs += QStringLiteral("/app/etc/gonnect");
    }

    dirs += QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/gonnect";

    return dirs;
}

QVariantMap buildEntries(const QStringList &files)
{
#ifdef Q_OS_LINUX
    const auto groupList = getUserGroups();
#else
    const auto groupList = QStringList();
#endif

    QMap<QString, QString> sourceMap;
    const QVariantMap resolved = ConfdReader::mergeFiles(files, groupList, sourceMap);

    if (!ConfigValidator::instance().validateConfig(resolved, sourceMap).isEmpty()) {
        // to keep the old behavior we just log a critical message here, but do not throw an exception or return an error code
        qCCritical(lcReadOnlySettings) << "Invalid configuration detected, you must fix this. GOnnect will not accept invalid configuration files in the future.";
    }

    return resolved;
}

struct ConfdCache
{
    QMutex mutex;
    bool valid = false;
    QVariantMap entries;
};

Q_GLOBAL_STATIC(ConfdCache, confdCache)

QVariantMap mergedEntries()
{
    auto *cache = confdCache();
    if (!cache) {
        return {};
    }

    const QMutexLocker locker(&cache->mutex);

    if (!cache->valid) {
        const auto files = ConfdReader::configFiles(defaultConfdDirs());
        cache->entries = buildEntries(files);
        cache->valid = true;
    }

    return cache->entries;
}

} // namespace

ReadOnlyConfdSettings::ReadOnlyConfdSettings(QObject *parent)
    : QSettings(NULL_DEVICE_NAME, QSettings::IniFormat, parent)
{
    setFallbacksEnabled(false);
    readConfd();
}

void ReadOnlyConfdSettings::readConfd()
{
    const QVariantMap entries = mergedEntries();

    for (auto it = entries.cbegin(), end = entries.cend(); it != end; ++it) {
        setValue(it.key(), it.value());
    }
}

void ReadOnlyConfdSettings::invalidateCache()
{
    if (auto *cache = confdCache()) {
        const QMutexLocker locker(&cache->mutex);
        cache->valid = false;
        cache->entries.clear();
    }
}

QString ReadOnlyConfdSettings::hashForSettingsGroup(const QString &group)
{
    beginGroup(group);

    QString groupSettingsStr;
    auto ck = childKeys();
    std::sort(ck.begin(), ck.end());

    for (const auto &key : std::as_const(ck)) {
        groupSettingsStr.append(key);
        groupSettingsStr.append(value(key, "").toString());
    }

    endGroup();

    return QCryptographicHash::hash(groupSettingsStr.toUtf8(), QCryptographicHash::Md5).toHex();
}

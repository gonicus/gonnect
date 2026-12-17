#pragma once
#include <QSettings>

struct ValidationError;

class ReadOnlyConfdSettings : public QSettings
{
    Q_OBJECT

public:
    explicit ReadOnlyConfdSettings(QObject *parent = nullptr);
    ~ReadOnlyConfdSettings() = default;

    QString hashForSettingsGroup(const QString &group);

    static void invalidateCache();

    // Returns the config files of the given conf.d directories in the order GOnnect reads them
    static QStringList configFiles(const QStringList &dirs);

    // Merges the given config files like GOnnect does on startup and validates the result
    static QList<ValidationError> validateFiles(const QStringList &files);

private:
    void readConfd();
};

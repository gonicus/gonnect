# pragma once

#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <nlohmann/json-schema.hpp>

struct ValidationError
{
    QString file;
    QString group;
    QString key;
    QString value;
    QString message;

    // Formats the error as "<file>: [<group>] <key>=<value>: <message>"
    QString toString() const;

    bool operator==(const ValidationError &) const = default;
};

class ConfigValidator : public QObject
{
public:
    static ConfigValidator &instance()
    {
        static ConfigValidator *_instance = nullptr;
        if (!_instance) {
            _instance = new ConfigValidator;
        }
        return *_instance;
    }

    // Returns all violations of the config schema, or an empty list if the settings are valid
    QList<ValidationError> validateConfig(const QVariantMap &settings,
                                          const QMap<QString, QString> &sourceMap);

private:
    explicit ConfigValidator(QObject *parent = nullptr);
    nlohmann::json settingsValueToJson(const QVariant &value);
    nlohmann::json settingsToJson(const QVariantMap &settings);

    nlohmann::json m_schema;
    nlohmann::json_schema::json_validator m_validator;
};

#include "ConfigValidator.h"
#include <QFile>
#include <QUrl>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <nlohmann/json-schema.hpp>

using nlohmann::json;
using nlohmann::json_schema::json_validator;

Q_LOGGING_CATEGORY(configValSettings, "gonnect.app.config")

namespace {
const json *findPropertySchema(const json &rootSchema, const QStringList &parts)
{
    const json *curr = &rootSchema;

    for (const QString &part : parts) {
        if (!curr->is_object()) {
            return nullptr;
        }

        // 1. lookup in properties
        const std::string key = part.toStdString();
        if (curr->contains("properties") && (*curr)["properties"].contains(key)) {
            curr = &(*curr)["properties"][key];
        } else if (curr->contains("patternProperties")) {
            bool matched = false;
            for (auto it = (*curr)["patternProperties"].begin();
                 it != (*curr)["patternProperties"].end(); ++it) {
                const std::string pattern = it.key();
                QRegularExpression re(QString::fromStdString(pattern));
                if (re.match(part).hasMatch()) {
                    curr = &it.value();
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                return nullptr; // not defined -> use fallback
            }

        } else {
            return nullptr; // not defined -> use fallback
        }

        // 2. if "$ref" is used (e. g. "#/$defs/MyType" or "#/definitions/MyType")
        if (curr->contains("$ref") && (*curr)["$ref"].is_string()) {
            std::string ref = (*curr)["$ref"].get<std::string>();
            if (ref.starts_with('#')) {
                ref.erase(0, 1); // remove '#' -> JSON Pointer
                const json::json_pointer ptr(ref);
                if (rootSchema.contains(ptr)) {
                    curr = &rootSchema[ptr];
                }
            }
        }
    }
    return curr->is_object() ? curr : nullptr;
}

std::string findExpectedType(const json &rootSchema, const QStringList &parts)
{
    const json *schema = findPropertySchema(rootSchema, parts);
    if (schema && schema->contains("type") && (*schema)["type"].is_string()) {
        return (*schema)["type"].get<std::string>();
    }
    return {};
}

class CustomErrorHandler : public nlohmann::json_schema::basic_error_handler
{
public:
    explicit CustomErrorHandler(const json &rootSchema, const QMap<QString, QString> &sourceMap)
        : m_rootSchema{ rootSchema }, m_sourceMap{ sourceMap }
    {
    }

    QList<ValidationError> errors;

    void error(const json::json_pointer &ptr, const json &instance,
               const std::string &message) override
    {
        nlohmann::json_schema::basic_error_handler::error(ptr, instance, message);

        const QString path = QString::fromStdString(ptr.to_string()).mid(1);
        ValidationError error{ .file = fileOf(path),
                               .group = path.section('/', 0, 0),
                               .key = path.section('/', 1),
                               .value = {},
                               .message = QString::fromStdString(message) };

        static const QRegularExpression missingPattern(
                "^required property '(.+)' not found in object$");
        if (const auto match = missingPattern.match(error.message); match.hasMatch()) {
            if (error.group.isEmpty()) {
                error.group = match.captured(1);
            } else {
                error.key = match.captured(1);
            }
            error.message = QStringLiteral("is missing");
        } else if (instance.is_primitive()) {
            error.value = QString::fromStdString(instance.dump());
            error.message =
                    withSchemaDetails(withoutFormatCheckPrefix(error.message, instance), path);
        }

        errors.append(error);
    }

private:
    const json &m_rootSchema;
    const QMap<QString, QString> &m_sourceMap;

    // Replaces generic type and enum messages by the expectations from the schema
    QString withSchemaDetails(const QString &message, const QString &path) const
    {
        const json *schema = findPropertySchema(m_rootSchema, path.split('/'));
        if (!schema) {
            return message;
        }

        if (message == QLatin1String("unexpected instance type") && schema->contains("type")) {
            return QStringLiteral("expected %1").arg(schemaValueToString((*schema)["type"]));
        }

        if (message == QLatin1String("instance not found in required enum")
            && schema->contains("enum")) {
            QStringList allowedValues;
            for (const json &allowedValue : (*schema)["enum"]) {
                allowedValues.append(schemaValueToString(allowedValue));
            }
            return QStringLiteral("must be one of: %1").arg(allowedValues.join(", "));
        }

        return message;
    }

    static QString schemaValueToString(const json &value)
    {
        return QString::fromStdString(value.is_string() ? value.get<std::string>() : value.dump());
    }

    // Turns "format-checking failed: <value> is not a URI ..." into "is not a URI ..."
    static QString withoutFormatCheckPrefix(const QString &message, const json &instance)
    {
        static const QString prefix = QStringLiteral("format-checking failed: ");
        if (!message.startsWith(prefix)) {
            return message;
        }
        QString result = message.mid(prefix.size());
        const QString value = instance.is_string()
                ? QString::fromStdString(instance.get<std::string>())
                : QString();
        if (result.startsWith(value)) {
            result = result.mid(value.size()).trimmed();
        }
        return result;
    }

    // Errors on whole sections (e.g. missing keys) have no own entry in the source map
    QString fileOf(const QString &path) const
    {
        if (m_sourceMap.contains(path)) {
            return m_sourceMap.value(path);
        }
        const QString sectionPrefix = path.section('/', 0, 0) + '/';
        // find all files that add something to this section
        QStringList files;
        for (auto it = m_sourceMap.cbegin(); it != m_sourceMap.cend(); ++it) {
            if (it.key().startsWith(sectionPrefix) && !files.contains(it.value())) {
                files.append(it.value());
            }
        }
        return files.join(",");
    }
};

json fallbackValueToJson(const QVariant &value)
{
    if (!value.isValid() || value.isNull()) {
        return nullptr;
    }
    if (value.typeId() == QMetaType::Bool) {
        return value.toBool();
    }
    if (value.typeId() == QMetaType::Int || value.typeId() == QMetaType::LongLong) {
        return value.toLongLong();
    }
    if (value.typeId() == QMetaType::Double) {
        return value.toDouble();
    }
    return value.toString().toStdString();
}

// QSettings returns a single INI value as QString, which QVariant::toList() splits into chars
QVariantList settingsValueToList(const QVariant &value)
{
    if (value.typeId() == QMetaType::QString) {
        const QString string = value.toString();
        if (string.isEmpty()) {
            return {};
        }
        return { string };
    }
    return value.toList();
}

json settingsValueToJsonWithSchema(const QVariant &value, const std::string &expectedType)
{
    if (!value.isValid() || value.isNull()) {
        return nullptr;
    }

    if (expectedType == "string") {
        return value.toString().toStdString();
    }
    if (expectedType == "boolean") {
        if (value.typeId() == QMetaType::Bool) {
            return value.toBool();
        }
        const QString s = value.toString().trimmed();
        if (s.compare("true", Qt::CaseInsensitive) == 0 || s == "1") {
            return true;
        }
        if (s.compare("false", Qt::CaseInsensitive) == 0 || s == "0") {
            return false;
        }
    }
    if (expectedType == "integer") {
        bool ok = false;
        const qlonglong v = value.toLongLong(&ok);
        if (ok) {
            return v;
        }
    }
    if (expectedType == "number") {
        bool ok = false;
        const double v = value.toDouble(&ok);
        if (ok) {
            return v;
        }
    }
    if (expectedType == "array") {
        json arr = json::array();
        const QVariantList valueList = settingsValueToList(value);
        for (const QVariant &item : valueList) {
            arr.push_back(fallbackValueToJson(item));
        }
        return arr;
    }

    // fallback, if type is not defined in schema (e. g. anyOf/oneOf) or conversion fails
    // -> validator.validate() will report this type error!
    return fallbackValueToJson(value);
}

} // namespace

ConfigValidator::ConfigValidator(QObject *parent)
    : QObject{ parent }, m_validator{ nullptr, nlohmann::json_schema::default_string_format_check }
{
    QFile schemaFile(":/config-schema.json");
    if (schemaFile.open(QIODevice::ReadOnly)) {
        try {
            m_schema = json::parse(schemaFile.readAll());
            m_validator.set_root_schema(m_schema);
        } catch (const std::exception &e) {
            qCFatal(configValSettings) << "Invalid schema: " << e.what() << "\n";
        }
    } else {
        qFatal(configValSettings) << "cannot load config-schema.json";
    }
}

json ConfigValidator::settingsToJson(const QVariantMap &settings)
{
    json root = json::object();

    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        const QStringList parts = it.key().split('/');
        const std::string expectedType = findExpectedType(m_schema, parts);

        json *current = &root;
        for (qsizetype i = 0; i < parts.size() - 1; ++i) {
            const std::string group = parts[i].toStdString();
            if (!(*current)[group].is_object()) {
                (*current)[group] = json::object();
            }
            current = &(*current)[group];
        }

        (*current)[parts.last().toStdString()] =
                settingsValueToJsonWithSchema(it.value(), expectedType);
    }

    return root;
}

QList<ValidationError> ConfigValidator::validateConfig(const QVariantMap &settings,
                                                       const QMap<QString, QString> &sourceMap)
{
    QList<ValidationError> errors;

    try {
        CustomErrorHandler err(m_schema, sourceMap);
        m_validator.validate(settingsToJson(settings), err);
        errors = err.errors;
    } catch (const std::exception &e) {
        ValidationError error;
        error.message = QString::fromStdString(e.what());
        errors.append(error);
    }

    std::sort(errors.begin(), errors.end(), [](const ValidationError &a, const ValidationError &b) {
        return std::tie(a.file, a.group, a.key) < std::tie(b.file, b.group, b.key);
    });

    for (const ValidationError &error : std::as_const(errors)) {
        qCCritical(configValSettings).noquote() << error.toString();
    }

    return errors;
}

QString ValidationError::toString() const
{
    QString location = file.isEmpty() ? QStringLiteral("<unknown file>") : file;
    if (!group.isEmpty()) {
        location += QStringLiteral(": [%1]").arg(group);
    }
    if (!key.isEmpty()) {
        location += ' ' + key;
    }
    if (!value.isEmpty()) {
        location += '=' + value;
    }
    return location + QStringLiteral(": ") + message;
}

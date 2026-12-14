#include "CrashReportContextModel.h"

#include <QJsonArray>
#include <QJsonDocument>

using namespace Qt::StringLiterals;

namespace {

QString toDisplayText(const QJsonValue &value)
{
    if (value.isObject()) {
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    }
    if (value.isArray()) {
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    }
    return value.toVariant().toString();
}

} // namespace

CrashReportContextModel::CrashReportContextModel(const QJsonObject &event, QObject *parent)
    : QAbstractListModel{ parent }
{
    const QJsonObject contexts = event.value("contexts"_L1).toObject();
    for (auto context = contexts.constBegin(); context != contexts.constEnd(); ++context) {
        const QJsonObject fields = context.value().toObject();

        for (auto field = fields.constBegin(); field != fields.constEnd(); ++field) {
            m_entries.append({ false, context.key(), field.key(), toDisplayText(field.value()) });
        }
    }

    const QJsonObject tags = event.value("tags"_L1).toObject();
    for (auto tag = tags.constBegin(); tag != tags.constEnd(); ++tag) {
        m_entries.append({ true, u"tags"_s, tag.key(), toDisplayText(tag.value()) });
    }
}

void CrashReportContextModel::removeExcludedFrom(QJsonObject &event) const
{
    QJsonObject contexts = event.value("contexts"_L1).toObject();
    QJsonObject tags = event.value("tags"_L1).toObject();

    for (const auto &entry : std::as_const(m_entries)) {
        if (entry.isIncluded) {
            continue;
        }

        if (entry.isTag) {
            tags.remove(entry.key);
        } else {
            QJsonObject context = contexts.value(entry.section).toObject();
            context.remove(entry.key);
            contexts.insert(entry.section, context);
        }
    }

    event.insert("contexts"_L1, contexts);
    event.insert("tags"_L1, tags);
}

Qt::ItemFlags CrashReportContextModel::flags(const QModelIndex &index) const
{
    return QAbstractListModel::flags(index) | Qt::ItemIsEditable;
}

QHash<int, QByteArray> CrashReportContextModel::roleNames() const
{
    return {
        { static_cast<int>(Roles::Section), "section" },
        { static_cast<int>(Roles::Key), "key" },
        { static_cast<int>(Roles::Value), "value" },
        { static_cast<int>(Roles::IsIncluded), "isIncluded" },
    };
}

int CrashReportContextModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant CrashReportContextModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }

    const auto &entry = m_entries.at(index.row());

    switch (static_cast<Roles>(role)) {

    case Roles::Section:
        return entry.section;
    case Roles::Key:
        return entry.key;
    case Roles::Value:
        return entry.value;
    case Roles::IsIncluded:
        return entry.isIncluded;
    }
    return {};
}

bool CrashReportContextModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (static_cast<Roles>(role) != Roles::IsIncluded
        || !checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return false;
    }

    m_entries[index.row()].isIncluded = value.toBool();
    Q_EMIT dataChanged(index, index, { role });
    return true;
}

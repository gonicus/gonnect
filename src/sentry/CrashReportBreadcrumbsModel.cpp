#include "CrashReportBreadcrumbsModel.h"

#include <QDateTime>

using namespace Qt::StringLiterals;

CrashReportBreadcrumbsModel::CrashReportBreadcrumbsModel(const QJsonArray &breadcrumbs,
                                                         QObject *parent)
    : QAbstractListModel{ parent }
{
    for (const auto &breadcrumb : breadcrumbs) {
        m_breadcrumbs.append({ breadcrumb.toObject(), true });
    }
}

QJsonArray CrashReportBreadcrumbsModel::toJson() const
{
    QJsonArray breadcrumbs;

    for (const auto &breadcrumb : std::as_const(m_breadcrumbs)) {
        if (breadcrumb.isIncluded) {
            breadcrumbs.append(breadcrumb.json);
        }
    }

    return breadcrumbs;
}

QHash<int, QByteArray> CrashReportBreadcrumbsModel::roleNames() const
{
    return {
        { static_cast<int>(Roles::Time), "time" },
        { static_cast<int>(Roles::Level), "level" },
        { static_cast<int>(Roles::Category), "category" },
        { static_cast<int>(Roles::Message), "message" },
        { static_cast<int>(Roles::IsIncluded), "isIncluded" },
    };
}

Qt::ItemFlags CrashReportBreadcrumbsModel::flags(const QModelIndex &index) const
{
    return QAbstractListModel::flags(index) | Qt::ItemIsEditable;
}

int CrashReportBreadcrumbsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_breadcrumbs.size();
}

QVariant CrashReportBreadcrumbsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }

    const auto &breadcrumb = m_breadcrumbs.at(index.row());

    switch (static_cast<Roles>(role)) {

    case Roles::Time: {
        const QString timestamp = breadcrumb.json.value("timestamp"_L1).toString();
        const QDateTime dateTime = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
        return dateTime.isValid() ? dateTime.toLocalTime().toString(u"hh:mm:ss"_s) : timestamp;
    }
    case Roles::Level:
        return breadcrumb.json.value("level"_L1).toString();
    case Roles::Category:
        return breadcrumb.json.value("category"_L1).toString();
    case Roles::Message:
        return breadcrumb.json.value("message"_L1).toString();
    case Roles::IsIncluded:
        return breadcrumb.isIncluded;
    }

    return {};
}

bool CrashReportBreadcrumbsModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return false;
    }

    auto &breadcrumb = m_breadcrumbs[index.row()];

    switch (static_cast<Roles>(role)) {

    case Roles::Message:
        breadcrumb.json.insert("message"_L1, value.toString());
        break;

    case Roles::IsIncluded:
        breadcrumb.isIncluded = value.toBool();
        break;

    default:
        return false;
    }

    Q_EMIT dataChanged(index, index, { role });
    return true;
}

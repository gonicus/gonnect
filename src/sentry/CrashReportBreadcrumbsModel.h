#pragma once

#include <QAbstractListModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QQmlEngine>

class CrashReportBreadcrumbsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    enum class Roles { Time = Qt::UserRole + 1, Level, Category, Message, IsIncluded };

    explicit CrashReportBreadcrumbsModel(const QJsonArray &breadcrumbs, QObject *parent = nullptr);

    QJsonArray toJson() const;

    virtual QHash<int, QByteArray> roleNames() const override;
    virtual Qt::ItemFlags flags(const QModelIndex &index) const override;
    virtual int rowCount(const QModelIndex &parent) const override;
    virtual QVariant data(const QModelIndex &index, int role) const override;
    virtual bool setData(const QModelIndex &index, const QVariant &value, int role) override;

private:
    struct Breadcrumb
    {
        QJsonObject json;
        bool isIncluded = true;
    };

    QList<Breadcrumb> m_breadcrumbs;
};

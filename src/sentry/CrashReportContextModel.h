#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QQmlEngine>

class CrashReportContextModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    enum class Roles { Section = Qt::UserRole + 1, Key, Value, IsIncluded };

    explicit CrashReportContextModel(const QJsonObject &event, QObject *parent = nullptr);

    void removeExcludedFrom(QJsonObject &event) const;

    virtual Qt::ItemFlags flags(const QModelIndex &index) const override;
    virtual QHash<int, QByteArray> roleNames() const override;
    virtual int rowCount(const QModelIndex &parent) const override;
    virtual QVariant data(const QModelIndex &index, int role) const override;
    virtual bool setData(const QModelIndex &index, const QVariant &value, int role) override;

private:
    struct Entry
    {
        bool isTag = false;
        QString section;
        QString key;
        QString value;
        bool isIncluded = true;
    };

    QList<Entry> m_entries;
};

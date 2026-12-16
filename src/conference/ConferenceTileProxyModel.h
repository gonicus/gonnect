#pragma once

#include <QSortFilterProxyModel>
#include <QQmlEngine>

class ConferenceTileProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_CLASSINFO("DefaultProperty", "sourceModel")
    Q_CLASSINFO("RegisterEnumClassesUnscoped", "false")

    Q_PROPERTY(QString ownId MEMBER m_ownId NOTIFY ownIdChanged FINAL)
    Q_PROPERTY(ConferenceTileProxyModel::SortStrategy sortStrategy MEMBER m_sortStrategy NOTIFY
                       sortStrategyChanged FINAL)

public:
    enum class SortStrategy { Alphabetical, LatestActivity, JoinTime };
    Q_ENUM(SortStrategy)

    explicit ConferenceTileProxyModel(QObject *parent = nullptr);

protected:
    bool lessThan(const QModelIndex &sourceLeft, const QModelIndex &sourceRight) const override;

private:
    QString m_ownId;
    SortStrategy m_sortStrategy = SortStrategy::Alphabetical;

Q_SIGNALS:
    void ownIdChanged();
    void sortStrategyChanged();
};

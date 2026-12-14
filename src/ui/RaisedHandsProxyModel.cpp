#include "RaisedHandsProxyModel.h"
#include "UsersModel.h"

RaisedHandsProxyModel::RaisedHandsProxyModel(QObject *parent) : QSortFilterProxyModel{ parent }
{
    setSortRole(static_cast<int>(UsersModel::Roles::HandRaisedDateTime));
    sort(0, Qt::AscendingOrder);
}

bool RaisedHandsProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const auto sourceIndex = sourceModel()->index(sourceRow, 0, sourceParent);
    return sourceIndex.data(static_cast<int>(UsersModel::Roles::IsHandRaised)).toBool();
}

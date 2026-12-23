#include "ConferenceTileProxyModel.h"
#include "ConferenceTileModel.h"

namespace {

QVariant roleData(const QModelIndex &index, UsersModel::Roles role)
{
    return index.data(static_cast<int>(role));
}
} // namespace

ConferenceTileProxyModel::ConferenceTileProxyModel(QObject *parent)
    : QSortFilterProxyModel{ parent }
{
    connect(this, &ConferenceTileProxyModel::ownIdChanged, this,
            &QSortFilterProxyModel::invalidate);
    connect(this, &ConferenceTileProxyModel::sortStrategyChanged, this,
            &QSortFilterProxyModel::invalidate);

    sort(0);
}

bool ConferenceTileProxyModel::lessThan(const QModelIndex &sourceLeft,
                                        const QModelIndex &sourceRight) const
{
    using Roles = UsersModel::Roles;

    const bool isLeftOwn = roleData(sourceLeft, Roles::Id).toString() == m_ownId;
    const bool isRightOwn = roleData(sourceRight, Roles::Id).toString() == m_ownId;
    if (isLeftOwn != isRightOwn) {
        return isLeftOwn;
    }

    const auto isScreenShareRole = static_cast<int>(ConferenceTileModel::TileRoles::IsScreenShare);
    const bool isLeftScreenShare = sourceLeft.data(isScreenShareRole).toBool();
    const bool isRightScreenShare = sourceRight.data(isScreenShareRole).toBool();
    if (isLeftScreenShare != isRightScreenShare) {
        return isLeftScreenShare;
    }
    if (isLeftScreenShare) {
        return sourceLeft.row() < sourceRight.row();
    }

    switch (m_sortStrategy) {

    case SortStrategy::Alphabetical:
        // Fallback/secondary strategy is alphabetical anyway
        break;

    case SortStrategy::LatestActivity: {
        const auto leftDateTime = roleData(sourceLeft, Roles::LatestActivityDateTime).toDateTime();
        const auto rightDateTime =
                roleData(sourceRight, Roles::LatestActivityDateTime).toDateTime();
        if (leftDateTime != rightDateTime) {
            return leftDateTime > rightDateTime;
        }
        break;
    }
    case SortStrategy::JoinTime:
        const auto leftJoinTime = roleData(sourceLeft, Roles::JoinedDateTime).toDateTime();
        const auto rightJoinTime = roleData(sourceRight, Roles::JoinedDateTime).toDateTime();
        if (leftJoinTime != rightJoinTime) {
            return leftJoinTime < rightJoinTime;
        }
        break;
    }

    const auto leftName = roleData(sourceLeft, Roles::DisplayName).toString();
    const auto rightName = roleData(sourceRight, Roles::DisplayName).toString();
    return leftName.localeAwareCompare(rightName) < 0;
}

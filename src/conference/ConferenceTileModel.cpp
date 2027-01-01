#include "ConferenceTileModel.h"
#include "IConferenceConnector.h"

ConferenceTileModel::ConferenceTileModel(QObject *parent) : UsersModel{ parent }
{
    connect(this, &UsersModel::conferenceConnectorChanged, this,
            &ConferenceTileModel::connectVideoModel);
    connect(this, &ConferenceTileModel::isScreenShareIncludedChanged, this,
            &ConferenceTileModel::updateScreenShares);
}

QHash<int, QByteArray> ConferenceTileModel::roleNames() const
{
    auto names = UsersModel::roleNames();
    names.insert(static_cast<int>(TileRoles::IsScreenShare), "isScreenShare");
    return names;
}

int ConferenceTileModel::rowCount(const QModelIndex &parent) const
{
    return UsersModel::rowCount(parent) + static_cast<int>(m_screenShares.size());
}

QVariant ConferenceTileModel::data(const QModelIndex &index, int role) const
{
    const int userCount = UsersModel::rowCount(QModelIndex());
    const bool isScreenShareRow = index.row() >= userCount;

    if (role == static_cast<int>(TileRoles::IsScreenShare)) {
        return isScreenShareRow;
    }
    if (!isScreenShareRow) {
        return UsersModel::data(index, role);
    }

    ConferenceVideoSource *screenShare = m_screenShares.value(index.row() - userCount);
    if (!screenShare) {
        return {};
    }

    switch (static_cast<UsersModel::Roles>(role)) {
    case UsersModel::Roles::Id:
        return screenShare->userId();

    case UsersModel::Roles::ScreenShareSource:
        return QVariant::fromValue(screenShare);

    default:
        return {};
    }
}

QList<QPointer<ConferenceVideoSource>> ConferenceTileModel::includedScreenShares() const
{
    QList<QPointer<ConferenceVideoSource>> screenShares;

    const auto *connector = conferenceConnector();
    if (!m_isScreenShareIncluded || !connector || !connector->videoModel()) {
        return screenShares;
    }

    const QString ownId = connector->ownId();
    const auto sources = connector->videoModel()->sources();
    for (auto *source : sources) {
        if (source->type() == ConferenceVideoSource::Type::ScreenShare && !source->isMuted()
            && source->userId() != ownId) {
            screenShares.append(source);
        }
    }

    return screenShares;
}

void ConferenceTileModel::updateScreenShares()
{
    const auto screenShares = includedScreenShares();
    if (screenShares == m_screenShares) {
        return;
    }

    const int first = UsersModel::rowCount(QModelIndex());

    if (!m_screenShares.isEmpty()) {
        beginRemoveRows(QModelIndex(), first, first + static_cast<int>(m_screenShares.size()) - 1);
        m_screenShares.clear();
        endRemoveRows();
    }

    if (!screenShares.isEmpty()) {
        beginInsertRows(QModelIndex(), first, first + static_cast<int>(screenShares.size()) - 1);
        m_screenShares = screenShares;
        endInsertRows();
    }
}

void ConferenceTileModel::connectVideoModel()
{
    delete m_videoModelContext;
    m_videoModelContext = nullptr;

    if (auto *connector = conferenceConnector()) {
        m_videoModelContext = new QObject(this);
        const auto update = [this]() { updateScreenShares(); };

        connect(connector, &IConferenceConnector::ownIdChanged, m_videoModelContext, update);

        if (const auto *videoModel = connector->videoModel()) {
            connect(videoModel, &QAbstractItemModel::rowsInserted, m_videoModelContext, update);
            connect(videoModel, &QAbstractItemModel::rowsRemoved, m_videoModelContext, update);
            connect(videoModel, &QAbstractItemModel::modelReset, m_videoModelContext, update);
            connect(videoModel, &QAbstractItemModel::dataChanged, m_videoModelContext, update);
        }
    }

    updateScreenShares();
}

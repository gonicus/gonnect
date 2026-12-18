#include "ConferenceStage.h"
#include "IConferenceConnector.h"

ConferenceStage::ConferenceStage(QObject *parent) : QObject{ parent } { }

void ConferenceStage::setConferenceConnector(IConferenceConnector *connector)
{
    if (m_conferenceConnector == connector) {
        return;
    }

    delete m_connectorContext;
    m_connectorContext = nullptr;
    m_conferenceConnector = connector;

    if (connector) {
        m_connectorContext = new QObject(this);
        const auto reelect = [this]() { update(); };

        connect(connector, &IConferenceConnector::userAdded, m_connectorContext, reelect);
        connect(connector, &IConferenceConnector::userRemoved, m_connectorContext, reelect);
        connect(connector, &IConferenceConnector::userChanged, m_connectorContext, reelect);
        connect(connector, &IConferenceConnector::usersCleared, m_connectorContext, reelect);
        connect(connector, &IConferenceConnector::ownIdChanged, m_connectorContext, reelect);
        connect(connector, &IConferenceConnector::isSharingScreenChanged, m_connectorContext,
                reelect);
        connect(connector, &IConferenceConnector::largeVideoUserChanged, m_connectorContext,
                reelect);

        if (const auto videoModel = connector->videoModel()) {
            connect(videoModel, &QAbstractItemModel::rowsInserted, m_connectorContext, reelect);
            connect(videoModel, &QAbstractItemModel::rowsRemoved, m_connectorContext, reelect);
            connect(videoModel, &QAbstractItemModel::modelReset, m_connectorContext, reelect);
            connect(videoModel, &QAbstractItemModel::dataChanged, m_connectorContext, reelect);
        }
    }

    update();
    Q_EMIT conferenceConnectorChanged();
}

ConferenceStage::Election ConferenceStage::elect() const
{
    if (!m_conferenceConnector) {
        return {};
    }

    const QString ownId = m_conferenceConnector->ownId();
    auto *pinnedUser = m_conferenceConnector->largeVideoUser();

    if (m_conferenceConnector->isSharingScreen() && !pinnedUser) {
        return { .user = m_conferenceConnector->userById(ownId),
                 .isScreenShare = true,
                 .isOwnScreenShare = true };
    }

    const auto *videoModel = m_conferenceConnector->videoModel();
    const auto sources = videoModel ? videoModel->sources() : QList<ConferenceVideoSource *>();

    // Latest started screen comes last
    for (auto it = sources.crbegin(); it != sources.crend(); ++it) {
        auto *source = *it;
        if (source->type() == ConferenceVideoSource::Type::ScreenShare && !source->isMuted()
            && source->userId() != ownId && (!pinnedUser || source->userId() == pinnedUser->id())) {
            auto *const camera =
                    videoModel->sourceOfUser(source->userId(), ConferenceVideoSource::Type::Camera);
            return { .user = m_conferenceConnector->userById(source->userId()),
                     .source = source,
                     .presenterCameraSource = (camera && !camera->isMuted()) ? camera : nullptr,
                     .isScreenShare = true };
        }
    }

    ConferenceUser *elected = pinnedUser;
    if (!elected) {
        const auto users = m_conferenceConnector->users();
        for (auto *user : users) {
            if (user->id() != ownId
                && (!elected
                    || user->latestActivityDateTime() > elected->latestActivityDateTime())) {
                elected = user;
            }
        }
    }

    if (!elected) {
        elected = m_conferenceConnector->userById(ownId);
    }
    if (!elected) {
        return {};
    }

    return { .user = elected,
             .source = videoModel
                     ? videoModel->sourceOfUser(elected->id(), ConferenceVideoSource::Type::Camera)
                     : nullptr };
}

void ConferenceStage::update()
{
    const Election election = elect();
    if (election != m_election) {
        m_election = election;
        Q_EMIT electionChanged();
    }
}

#pragma once

#include "ConferenceVideoSource.h"

#include <QAbstractListModel>
#include <QQmlEngine>

class ConferenceUser;
class IConferenceConnector;

class UsersModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(IConferenceConnector *conferenceConnector MEMBER m_conferenceConnector NOTIFY
                       conferenceConnectorChanged FINAL)

public:
    enum class Roles {
        Id = Qt::UserRole + 1,
        DisplayName,
        Role,
        IsAudioMuted,
        IsVideoMuted,
        IsDominantSpeaker,
        IsHandRaised,
        HandRaisedDateTime,
        Email,
        IsAuthenticated,
        CameraSource,
        ScreenShareSource,
        JoinedDateTime,
        LatestActivityDateTime,

        // Dummy element such that the enum can be extended in ConferenceTileModel
        LastRole
    };

    explicit UsersModel(QObject *parent = nullptr);

    IConferenceConnector *conferenceConnector() const { return m_conferenceConnector; }

    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent) const override;
    QVariant data(const QModelIndex &index, int role) const override;

private Q_SLOTS:
    void onConferenceConnectorChanged();

private:
    ConferenceVideoSource *videoSource(const ConferenceUser *user,
                                       ConferenceVideoSource::Type type) const;
    void notifyVideoSourcesChanged();

    IConferenceConnector *m_conferenceConnector = nullptr;
    QObject *m_jistiConnectorContext = nullptr;

Q_SIGNALS:
    void conferenceConnectorChanged();
};

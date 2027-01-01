#pragma once

#include <QObject>
#include <QPointer>
#include <qqmlregistration.h>

#include "IConferenceConnector.h"

class ConferenceStage : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(IConferenceConnector *conferenceConnector READ conferenceConnector WRITE
                       setConferenceConnector NOTIFY conferenceConnectorChanged FINAL)
    Q_PROPERTY(ConferenceUser *user READ user NOTIFY electionChanged FINAL)
    Q_PROPERTY(ConferenceVideoSource *source READ source NOTIFY electionChanged FINAL)
    Q_PROPERTY(ConferenceVideoSource *presenterCameraSource READ presenterCameraSource NOTIFY
                       electionChanged FINAL)
    Q_PROPERTY(bool isScreenShare READ isScreenShare NOTIFY electionChanged FINAL)
    Q_PROPERTY(bool isOwnScreenShare READ isOwnScreenShare NOTIFY electionChanged FINAL)

public:
    explicit ConferenceStage(QObject *parent = nullptr);

    IConferenceConnector *conferenceConnector() const { return m_conferenceConnector; }
    void setConferenceConnector(IConferenceConnector *connector);

    ConferenceUser *user() const { return m_election.user; }
    ConferenceVideoSource *source() const { return m_election.source; }
    ConferenceVideoSource *presenterCameraSource() const
    {
        return m_election.presenterCameraSource;
    }
    bool isScreenShare() const { return m_election.isScreenShare; }
    bool isOwnScreenShare() const { return m_election.isOwnScreenShare; }

Q_SIGNALS:
    void conferenceConnectorChanged();
    void electionChanged();

private:
    struct Election
    {
        ConferenceUser *user = nullptr;
        ConferenceVideoSource *source = nullptr;
        ConferenceVideoSource *presenterCameraSource = nullptr;
        bool isScreenShare = false;
        bool isOwnScreenShare = false;

        bool operator==(const Election &) const = default;
    };

    Election elect() const;
    void update();

    QPointer<IConferenceConnector> m_conferenceConnector;
    QObject *m_connectorContext = nullptr;
    Election m_election;
};

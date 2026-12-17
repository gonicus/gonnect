#include "JitsiSession.h"
#include "ConferenceChatRoom.h"
#include "ErrorBus.h"
#include "GlobalMuteState.h"
#include "JitsiConnector.h"
#include "JitsiVideoBridge.h"
#include "Notification.h"
#include "NotificationManager.h"

#include <QLoggingCategory>
#include <QVariantMap>

#include <variant>

Q_LOGGING_CATEGORY(lcJitsiSession, "gonnect.conference.session")

using namespace Qt::Literals::StringLiterals;

namespace {

QVariantList toVariantList(const QList<JitsiSessionProtocol::MediaDevice> &devices,
                           const QString &type)
{
    QVariantList list;
    for (const auto &device : devices) {
        list.append(QVariantMap{
                { u"deviceId"_s, device.deviceId },
                { u"groupId"_s, device.groupId },
                { u"kind"_s, type },
                { u"label"_s, device.label },
        });
    }
    return list;
}
} // namespace

JitsiSession::JitsiSession(JitsiConnector *connector, JitsiVideoBridge *bridge, QObject *parent)
    : QObject{ parent }, m_connector{ connector }, m_bridge{ bridge }
{
    connect(m_bridge, &JitsiVideoBridge::controlMessageReceived, this, &JitsiSession::receiveEvent);

    connect(m_connector, &JitsiConnector::executeLeaveRoomCommand, this, [this]() {
        m_isJoined = false;
        send(JitsiSessionProtocol::leaveCommand());
    });

    connect(m_connector, &JitsiConnector::executeEndConferenceCommand, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::endConferenceCommand());
        m_isJoined = false;
    });

    connect(m_connector, &JitsiConnector::videoQualityChanged, this,
            &JitsiSession::applyVideoQuality);

    connect(m_connector, &JitsiConnector::isOnHoldChanged, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::setOnHoldCommand(m_connector->isOnHold()));
    });

    connect(m_connector, &JitsiConnector::executeToggleShareScreenCommand, this, [this]() {
        sendIfJoined(
                JitsiSessionProtocol::setScreenSharingCommand(!m_connector->isSharingScreen()));
    });

    connect(m_connector, &JitsiConnector::executeSetLobbyEnabledCommand, this,
            [this](bool isEnabled) {
                sendIfJoined(JitsiSessionProtocol::setLobbyEnabledCommand(isEnabled));
            });

    connect(m_connector, &JitsiConnector::executeAnswerKnockingParticipant, this,
            [this](const QString &participantId, bool isApproved) {
                sendIfJoined(
                        JitsiSessionProtocol::answerLobbyUserCommand(participantId, isApproved));
            });

    connect(m_connector, &JitsiConnector::executeToggleAudioCommand, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::setAudioMutedCommand(!m_connector->isAudioMuted()));
    });

    connect(m_connector, &JitsiConnector::executeToggleVideoCommand, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::setVideoMutedCommand(m_connector->isVideoMuted()));
    });

    connect(m_connector, &JitsiConnector::executeSetAudioInputDeviceCommand, this,
            [this](const QString &deviceId) {
                send(JitsiSessionProtocol::setAudioInputDeviceCommand(deviceId));
            });

    connect(m_connector, &JitsiConnector::executeSetAudioOutputDeviceCommand, this,
            [this](const QString &deviceId) {
                send(JitsiSessionProtocol::setAudioOutputDeviceCommand(deviceId));
            });

    connect(m_connector, &JitsiConnector::executeKickUserCommand, this,
            [this](const QString &participantId) {
                sendIfJoined(JitsiSessionProtocol::kickParticipantCommand(participantId));
            });

    connect(m_connector, &JitsiConnector::executeGrantModeratorCommand, this,
            [this](const QString &participantId) {
                sendIfJoined(JitsiSessionProtocol::grantModeratorCommand(participantId));
            });

    connect(m_connector, &JitsiConnector::executeMuteAllCommand, this,
            [this]() { sendIfJoined(JitsiSessionProtocol::muteAllCommand()); });

    connect(m_connector, &JitsiConnector::executeToggleRaiseHandCommand, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::setHandRaisedCommand(!m_connector->isHandRaised()));
    });

    connect(m_connector, &JitsiConnector::executeLowerHandCommand, this,
            [this](const QString &participantId) {
                sendIfJoined(JitsiSessionProtocol::lowerHandCommand(participantId));
            });

    connect(m_connector, &JitsiConnector::executeLowerAllHandsCommand, this,
            [this]() { sendIfJoined(JitsiSessionProtocol::lowerAllHandsCommand()); });

    connect(m_connector, &JitsiConnector::executeSetNoiseSupressionCommand, this,
            [this](bool isEnabled) {
                sendIfJoined(JitsiSessionProtocol::setNoiseSuppressionCommand(isEnabled));
            });

    connect(m_connector, &JitsiConnector::executeToggleSubtitlesCommand, this, [this]() {
        sendIfJoined(JitsiSessionProtocol::setTranscriptionRequestedCommand(
                !m_connector->isTranscriptionActive()));
    });

    connect(m_connector, &JitsiConnector::executePasswordCommand, this,
            [this](const QString &password) {
                if (m_isJoined) {
                    send(JitsiSessionProtocol::setRoomPasswordCommand(password));
                } else {
                    send(JitsiSessionProtocol::joinWithPasswordCommand(password));
                }
            });

    if (const auto *chatRoom = qobject_cast<const ConferenceChatRoom *>(m_connector->chatRoom())) {
        connect(chatRoom, &ConferenceChatRoom::sendMessageRequested, this,
                [this](const QString &text) {
                    sendIfJoined(JitsiSessionProtocol::sendMessageCommand(text));
                });
    }
}

QString JitsiSession::endedMessage(const QString &reason) const
{
    if (reason == "conference.destroyed"_L1) {
        return tr("A moderator ended the conference for all participants.");
    }
    if (reason == "conference.connectionError.accessDenied"_L1) {
        return tr("A moderator did not let you in.");
    }
    if (reason == "conference.kicked"_L1) {
        return tr("A moderator removed you from the conference.");
    }
    if (reason == "conference.time_limit"_L1 || reason == "connection.timeLimitError"_L1) {
        return tr("The time limit of the conference was reached.");
    }
    return {};
}

QString JitsiSession::failureMessage(const QString &reason) const
{
    if (reason == "connection.droppedError"_L1 || reason == "connection.disconnected"_L1) {
        return tr("The connection to the conference server was lost.");
    }
    if (reason == "connection.passwordRequired"_L1
        || reason == "conference.authenticationRequired"_L1
        || reason == "conference.connectionError.notAllowed"_L1) {
        return tr("You are not allowed to join this conference.");
    }
    if (reason.startsWith("connection."_L1)) {
        return tr("The conference server could not be reached.");
    }
    if (reason == "conference.iceFailed"_L1) {
        return tr("No media connection could be established. A firewall might block it.");
    }
    if (reason == "conference.focusLeft"_L1 || reason == "conference.focusDisconnected"_L1
        || reason == "conference.videobridgeNotAvailable"_L1
        || reason == "conference.gracefulShutdown"_L1) {
        return tr("The conference service is currently not available. Please try again later.");
    }
    if (reason == "conference.max_users"_L1) {
        return tr("The conference has reached its maximum number of participants.");
    }
    if (reason == "libraryNotLoaded"_L1) {
        return tr("The conference software could not be loaded from the server.");
    }
    if (reason == "libraryIncompatible"_L1) {
        return tr("The conference software on the server is incompatible with this version of "
                  "GOnnect.");
    }
    return tr("Conference failed: %1").arg(reason);
}

void JitsiSession::receiveEvent(const QString &message)
{
    const auto event = JitsiSessionProtocol::parseEvent(message);
    if (!event) {
        qCWarning(lcJitsiSession) << "Invalid event:" << event.error();
        return;
    }

    std::visit([this](const auto &value) { handle(value); }, *event);
}

void JitsiSession::handle(const JitsiSessionProtocol::Joined &joined)
{
    qCInfo(lcJitsiSession) << "Joined conference as" << joined.participantId;

    m_connector->apiLoadingFinishedInternal();
    m_connector->setJitsiId(joined.participantId);
    m_connector->setUserRole(joined.participantId, joined.role);
    m_connector->setVideoAvailableInternal(true);
    m_connector->setIsWaitingInLobbyInternal(false);
    m_isJoined = true;

    applyVideoQuality();
    send(JitsiSessionProtocol::setOnHoldCommand(m_connector->isOnHold()));

    const bool isAudioMuted = m_connector->isOnHold() || GlobalMuteState::instance().isMuted();
    send(JitsiSessionProtocol::setAudioMutedCommand(isAudioMuted));
    send(JitsiSessionProtocol::setVideoMutedCommand(m_connector->isVideoMuted()));
}

void JitsiSession::handle(const JitsiSessionProtocol::RoleChanged &roleChanged)
{
    m_connector->setUserRole(roleChanged.participantId, roleChanged.role);
}

void JitsiSession::handle(const JitsiSessionProtocol::UserJoined &userJoined)
{
    m_connector->addUser(userJoined.participantId, userJoined.displayName, userJoined.email,
                         userJoined.isAuthenticated);
    m_connector->setUserRole(userJoined.participantId, userJoined.role);
}

void JitsiSession::handle(const JitsiSessionProtocol::UserLeft &userLeft)
{
    m_connector->removeUser(userLeft.participantId);
}

void JitsiSession::handle(const JitsiSessionProtocol::DisplayNameChanged &displayNameChanged)
{
    m_connector->setUserDisplayName(displayNameChanged.participantId,
                                    displayNameChanged.displayName);
}

void JitsiSession::handle(const JitsiSessionProtocol::ParticipantMuted &participantMuted)
{
    qCDebug(lcJitsiSession) << "Participant" << participantMuted.participantId
                            << "audio muted:" << participantMuted.isAudioMuted
                            << "video muted:" << participantMuted.isVideoMuted;

    m_connector->setUserAudioMuted(participantMuted.participantId, participantMuted.isAudioMuted);
    m_connector->setUserVideoMuted(participantMuted.participantId, participantMuted.isVideoMuted);
}

void JitsiSession::handle(const JitsiSessionProtocol::HandRaised &handRaised)
{
    qCDebug(lcJitsiSession) << "Participant" << handRaised.participantId << "hand raised at"
                            << handRaised.dateTime;

    m_connector->setUserHandRaisedDateTime(handRaised.participantId, handRaised.dateTime);
    if (handRaised.participantId == m_connector->ownId()) {
        m_connector->setIsHandRaisedInternal(handRaised.dateTime.isValid());
    }
}

void JitsiSession::handle(const JitsiSessionProtocol::DominantSpeaker &dominantSpeaker)
{
    qCDebug(lcJitsiSession) << "Dominant speaker:" << dominantSpeaker.participantId;
    m_connector->setDominantSpeakerById(dominantSpeaker.participantId);
}

void JitsiSession::handle(const JitsiSessionProtocol::MessageReceived &message)
{
    m_connector->addIncomingMessage(message.participantId, message.displayName, message.text,
                                    message.dateTime, false, message.isFromHistory);
}

void JitsiSession::handle(
        const JitsiSessionProtocol::NoiseSuppressionChanged &noiseSuppressionChanged)
{
    qCInfo(lcJitsiSession) << "Noise suppression:" << noiseSuppressionChanged.isEnabled;
    m_connector->setIsNoiseSuppressionEnabledInternal(noiseSuppressionChanged.isEnabled);
}

void JitsiSession::handle(const JitsiSessionProtocol::AudioMuted &audioMuted)
{
    m_connector->setAudioMuted(audioMuted.isMuted);
    m_connector->setUserAudioMuted(m_connector->ownId(), audioMuted.isMuted);
}

void JitsiSession::handle(const JitsiSessionProtocol::VideoMuted &videoMuted)
{
    m_connector->setVideoMutedInternal(videoMuted.isMuted);
    m_connector->setUserVideoMuted(m_connector->ownId(), videoMuted.isMuted);
}

void JitsiSession::handle(const JitsiSessionProtocol::Devices &devices)
{
    m_connector->setJitsiDevices({
            { u"audioInput"_s, toVariantList(devices.audioInputs, u"audioinput"_s) },
            { u"audioOutput"_s, toVariantList(devices.audioOutputs, u"audiooutput"_s) },
    });
}

void JitsiSession::handle(const JitsiSessionProtocol::PasswordRequired &)
{
    qCInfo(lcJitsiSession) << "Conference requires a password";
    m_connector->onPasswordRequired();
}

void JitsiSession::handle(const JitsiSessionProtocol::RoomLockChanged &roomLockChanged)
{
    qCInfo(lcJitsiSession) << "Room locked:" << roomLockChanged.isLocked;
    m_connector->setIsRoomLockedInternal(roomLockChanged.isLocked);
}

void JitsiSession::handle(const JitsiSessionProtocol::ScreenSharing &screenSharing)
{
    qCInfo(lcJitsiSession) << "Sharing screen:" << screenSharing.isSharing;
    m_connector->setIsSharingScreenInternal(screenSharing.isSharing);
}

void JitsiSession::handle(const JitsiSessionProtocol::TranscriptionChanged &transcriptionChanged)
{
    qCInfo(lcJitsiSession) << "Transcription active:" << transcriptionChanged.isActive;
    m_connector->setTranscriptionActive(transcriptionChanged.isActive);
}

void JitsiSession::handle(const JitsiSessionProtocol::TranscriptionReceived &transcription)
{
    const QString finalText = transcription.isFinal ? transcription.text : QString();
    const QString pendingText = transcription.isFinal ? QString() : transcription.text;

    m_connector->addTranscriptionChunk(transcription.messageId, transcription.participantId,
                                       transcription.displayName, QString(), transcription.language,
                                       finalText, pendingText, QString());
}

void JitsiSession::handle(const JitsiSessionProtocol::LobbyWaiting &)
{
    qCInfo(lcJitsiSession) << "Waiting in lobby";
    m_connector->setIsWaitingInLobbyInternal(true);
}

void JitsiSession::handle(
        const JitsiSessionProtocol::MediaConnectionChanged &mediaConnectionChanged)
{
    qCInfo(lcJitsiSession) << "Media connection interrupted:"
                           << mediaConnectionChanged.isInterrupted;
    m_connector->setIsConnectionInterruptedInternal(mediaConnectionChanged.isInterrupted);
}

void JitsiSession::handle(const JitsiSessionProtocol::LobbyChanged &lobbyChanged)
{
    qCInfo(lcJitsiSession) << "Lobby enabled:" << lobbyChanged.isEnabled;
    m_connector->setIsLobbyEnabledInternal(lobbyChanged.isEnabled);
}

void JitsiSession::handle(const JitsiSessionProtocol::LobbyUserJoined &lobbyUserJoined)
{
    qCInfo(lcJitsiSession) << "Participant" << lobbyUserJoined.participantId
                           << "knocks (= is in lobby)";
    m_connector->addKnockingParticipant(lobbyUserJoined.participantId, lobbyUserJoined.displayName);
}

void JitsiSession::handle(const JitsiSessionProtocol::LobbyUserLeft &lobbyUserLeft)
{
    qCInfo(lcJitsiSession) << "Participant" << lobbyUserLeft.participantId << "left the lobby";
    m_connector->removeKnockingParticipant(lobbyUserLeft.participantId);
}

void JitsiSession::handle(const JitsiSessionProtocol::Failed &failed)
{
    qCWarning(lcJitsiSession) << "Conference failed:" << failed.reason;
    m_isJoined = false;

    if (!m_connector->isInConference()) {
        return;
    }

    // Dispatch failure as notification or "real" error
    const QString message = endedMessage(failed.reason);
    if (message.isEmpty()) {
        ErrorBus::instance().error(failureMessage(failed.reason));
    } else {
        const auto title = tr("[%1] Conference ended").arg(m_connector->conferenceName());
        auto *notification =
                new Notification(title, message, Notification::Priority::normal, false, this);
        notification->setIcon(":/icons/gonnect.svg");
        NotificationManager::instance().add(notification);
    }

    m_connector->leaveConference();
}

void JitsiSession::applyVideoQuality()
{
    const auto quality = m_connector->videoQuality();

    // AudioOnly -> no video; do not turn on automatically
    if (quality == IConferenceConnector::VideoQuality::AudioOnly && !m_connector->isVideoMuted()) {
        m_connector->setVideoMuted(true);
    }

    sendIfJoined(
            JitsiSessionProtocol::setVideoQualityCommand(JitsiConnector::maxVideoHeight(quality)));
}

void JitsiSession::send(const QString &command)
{
    m_bridge->sendControlMessage(command);
}

void JitsiSession::sendIfJoined(const QString &command)
{
    if (m_isJoined) {
        send(command);
    } else {
        qCWarning(lcJitsiSession) << "Jitsi session not joined, dropping command:" << command;
    }
}

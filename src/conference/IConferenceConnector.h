#pragma once

#include "ICallState.h"
#include "IChatRoom.h"
#include "ConferenceUser.h"
#include "ConferenceVideoModel.h"
#include "CallHistoryItem.h"

#include <QPointer>

class ChatMessage;

class IConferenceConnector : public ICallState
{
    Q_OBJECT
    Q_CLASSINFO("RegisterEnumClassesUnscoped", "false")
    QML_ELEMENT
    QML_UNCREATABLE("")

    Q_PROPERTY(bool isInitialized READ isInitialized NOTIFY isInitializedChanged FINAL)
    Q_PROPERTY(bool isInConference READ isInConference NOTIFY isInConferenceChanged FINAL)
    Q_PROPERTY(
            bool isPasswordRequired READ isPasswordRequired NOTIFY isPasswordRequiredChanged FINAL)
    Q_PROPERTY(bool isRoomLocked READ isRoomLocked NOTIFY isRoomLockedChanged FINAL)
    Q_PROPERTY(QString roomPassword READ roomPassword NOTIFY roomPasswordChanged FINAL)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayNameChanged FINAL)
    Q_PROPERTY(QString conferenceName READ conferenceName NOTIFY conferenceNameChanged FINAL)
    Q_PROPERTY(QUrl conferenceUrl READ conferenceUrl NOTIFY conferenceUrlChanged FINAL)
    Q_PROPERTY(bool isOnHold READ isOnHold NOTIFY isOnHoldChanged FINAL)
    Q_PROPERTY(bool isAudioAvailable READ isAudioAvailable NOTIFY isAudioAvailableChanged FINAL)
    Q_PROPERTY(bool isVideoAvailable READ isVideoAvailable NOTIFY isVideoAvailableChanged FINAL)
    Q_PROPERTY(bool isAudioMuted READ isAudioMuted NOTIFY isAudioMutedChanged FINAL)
    Q_PROPERTY(bool isVideoMuted READ isVideoMuted NOTIFY isVideoMutedChanged FINAL)
    Q_PROPERTY(bool isHandRaised READ isHandRaised NOTIFY isHandRaisedChanged FINAL)
    Q_PROPERTY(bool isTileView READ isTileView NOTIFY isTileViewChanged FINAL)
    Q_PROPERTY(bool isSharingScreen READ isSharingScreen NOTIFY isSharingScreenChanged FINAL)
    Q_PROPERTY(bool isNoiseSuppressionEnabled READ isNoiseSuppressionEnabled NOTIFY
                       isNoiseSuppressionEnabledChanged FINAL)
    Q_PROPERTY(
            bool isSubtitlesEnabled READ isSubtitlesEnabled NOTIFY isSubtitlesEnabledChanged FINAL)

    Q_PROPERTY(bool hasWhiteboard READ hasWhiteboard NOTIFY hasWhiteboardChanged FINAL)
    Q_PROPERTY(bool hasTextpad READ hasTextpad NOTIFY hasTextpadChanged FINAL)
    Q_PROPERTY(bool hasDialIn READ hasDialIn NOTIFY hasDialInChanged FINAL)
    Q_PROPERTY(bool hasTranscription READ hasTranscription NOTIFY hasTranscriptionChanged FINAL)
    Q_PROPERTY(bool isTranscriptionActive READ isTranscriptionActive NOTIFY
                       isTranscriptionActiveChanged FINAL)
    Q_PROPERTY(bool isLobbyEnabled READ isLobbyEnabled NOTIFY isLobbyEnabledChanged FINAL)
    Q_PROPERTY(bool isWaitingInLobby READ isWaitingInLobby NOTIFY isWaitingInLobbyChanged FINAL)
    Q_PROPERTY(bool isConnectionInterrupted READ isConnectionInterrupted NOTIFY
                       isConnectionInterruptedChanged FINAL)

    Q_PROPERTY(IConferenceConnector::VideoQuality videoQuality READ videoQuality NOTIFY
                       videoQualityChanged FINAL)
    Q_PROPERTY(QString ownId READ ownId NOTIFY ownIdChanged FINAL)
    Q_PROPERTY(ConferenceUser::Role ownRole READ ownRole NOTIFY ownRoleChanged FINAL)
    Q_PROPERTY(uint numberOfUsers READ numberOfUsers NOTIFY numberOfUsersChanged FINAL)
    Q_PROPERTY(
            ConferenceUser *largeVideoUser READ largeVideoUser NOTIFY largeVideoUserChanged FINAL)
    Q_PROPERTY(ConferenceVideoModel *videoModel READ videoModel CONSTANT FINAL)

public:
    IConferenceConnector(QObject *parent = nullptr) : ICallState{ parent } { }

    enum class Capability {
        AudioMute = 1,
        ChatInCall,
        Holdable,
        RaiseHand,
        ScreenShare,
        Sharable,
        Subtitles,
        MuteAll,
        NoiseSuppression,
        UserRoles,
        UserKickable,
        RoomPassword,
        ShareUrl,
        Textpad,
        TileView,
        VideoMute,
        VideoQualityAdjustable,
        Whiteboard,
        Transcription,
        VirtualBackground,
        Lobby
    };
    Q_ENUM(Capability)

    Q_INVOKABLE virtual bool
    hasCapability(const IConferenceConnector::Capability capabilityToCheck) const = 0;

    enum class StartFlag {
        AudioActive = 1 << 0,
        VideoActive = 1 << 1,
        ScreenShareActive = 1 << 2,
        WindowShareActive = 1 << 3
    };
    Q_ENUM(StartFlag)
    Q_DECLARE_FLAGS(StartFlags, StartFlag)
    Q_FLAG(StartFlags)

    virtual bool isInitialized() = 0;
    virtual bool isInConference() const = 0;
    /// User must enter password
    virtual bool isPasswordRequired() const = 0;
    /// Room is protected by password (does not mean user must enter one)
    virtual bool isRoomLocked() const = 0;
    virtual QString roomPassword() const = 0;
    Q_INVOKABLE virtual void setRoomPassword(QString password) = 0;
    Q_INVOKABLE virtual void joinConference(const QString &conferenceId, const QString &displayName,
                                            IConferenceConnector::StartFlags startFlags) = 0;
    Q_INVOKABLE virtual void enterPassword(const QString &password, bool rememberPassword) = 0;
    Q_INVOKABLE virtual void leaveConference() = 0;
    Q_INVOKABLE virtual void terminateConference() = 0;
    Q_INVOKABLE virtual QDateTime establishedDateTime() const = 0;

    Q_INVOKABLE virtual void
    setCallHistoryItem(QPointer<CallHistoryItem> callHistoryItem = QPointer<CallHistoryItem>()) = 0;

    Q_INVOKABLE virtual void setDisplayName(const QString &displayName) = 0;
    virtual QString displayName() const = 0;
    virtual QString conferenceName() const = 0;
    virtual QUrl conferenceUrl() const = 0;
    virtual QUrl baseUrl() const = 0;

    enum class VideoQuality { AudioOnly, Minimum, Low, Average, High, Maximum };
    Q_ENUM(VideoQuality)

    Q_INVOKABLE virtual void setVideoQuality(IConferenceConnector::VideoQuality) = 0;
    virtual VideoQuality videoQuality() const = 0;

    virtual bool isAudioAvailable() const = 0;
    virtual bool isVideoAvailable() const = 0;

    Q_INVOKABLE virtual void setOnHold(bool shallHold) = 0;
    virtual bool isOnHold() const = 0;

    Q_INVOKABLE virtual void setAudioMuted(bool shallMute) = 0;
    virtual bool isAudioMuted() const = 0;

    Q_INVOKABLE virtual void setVideoMuted(bool shallMute) = 0;
    virtual bool isVideoMuted() const = 0;

    Q_INVOKABLE virtual void setHandRaised(bool handRaised) = 0;
    virtual bool isHandRaised() const = 0;

    Q_INVOKABLE virtual void setTileView(bool showTileView) = 0;
    virtual bool isTileView() const = 0;

    Q_INVOKABLE virtual void setSharingScreen(bool shareScreen) = 0;
    virtual bool isSharingScreen() const = 0;

    Q_INVOKABLE virtual void setNoiseSuppressionEnabled(bool enabled) = 0;
    virtual bool isNoiseSuppressionEnabled() const = 0;

    Q_INVOKABLE virtual void setSubtitlesEnabled(bool enabled) = 0;
    virtual bool isSubtitlesEnabled() const = 0;

    Q_INVOKABLE virtual IChatRoom *chatRoom() = 0;

    virtual QString ownId() const = 0;
    virtual QString ownDisplayName() = 0;
    virtual ConferenceUser::Role ownRole() const = 0;

    virtual bool hasWhiteboard() const = 0;
    Q_INVOKABLE virtual void toggleWhiteboard() = 0;

    virtual bool hasTextpad() const = 0;

    virtual bool hasTranscription() const = 0;
    virtual bool isTranscriptionActive() const = 0;
    Q_INVOKABLE virtual void
    addTranscriptionChunk(const QString &messageId, const QString &participantId,
                          const QString &participantName, const QString &participantAvatarUrl,
                          const QString &language, const QString &finalText,
                          const QString &stableText, const QString &unstableText) = 0;

    virtual bool hasDialIn() const = 0;
    Q_INVOKABLE virtual void requestDialInInfo() = 0;

    virtual QList<ConferenceUser *> users() const = 0;
    virtual uint numberOfUsers() const = 0;
    Q_INVOKABLE virtual ConferenceUser *userById(const QString &userId) const = 0;

    Q_INVOKABLE virtual void kickUser(const QString &userId) = 0;
    virtual void kickUser(ConferenceUser *user) = 0;

    /// Lower hand of a user (if moderator)
    Q_INVOKABLE virtual void lowerHand(const QString &userId) = 0;

    /// Lower hand of alls users (if moderator)
    Q_INVOKABLE virtual void lowerAllHands() = 0;

    Q_INVOKABLE virtual void grantUserRole(const QString &userId, ConferenceUser::Role newRole) = 0;
    virtual void grantUserRole(ConferenceUser *user, ConferenceUser::Role newRole) = 0;
    virtual ConferenceUser *largeVideoUser() const = 0;
    virtual void setLargeVideoUser(ConferenceUser *user) = 0;
    Q_INVOKABLE virtual void setLargeVideoUserById(const QString &id) = 0;

    virtual ConferenceVideoModel *videoModel() const = 0;

    Q_INVOKABLE virtual void muteAll() = 0;

    virtual bool isLobbyEnabled() const = 0;
    Q_INVOKABLE virtual void setLobbyEnabled(bool enabled) = 0;

    /// This client is waiting for moderator to have entrance granted
    virtual bool isWaitingInLobby() const = 0;

    /// Media connection is lost and being restored
    virtual bool isConnectionInterrupted() const = 0;

    Q_INVOKABLE virtual void showVirtualBackgroundDialog() = 0;

    Q_INVOKABLE virtual void answerKnockingParticipant(const QString &id, bool approved) = 0;

Q_SIGNALS:
    void isInitializedChanged();
    void isInConferenceChanged();
    void hasWhiteboardChanged();
    void hasTextpadChanged();
    void hasDialInChanged();
    void hasTranscriptionChanged();
    void isTranscriptionActiveChanged();
    void isLobbyEnabledChanged();
    void isWaitingInLobbyChanged();
    void isConnectionInterruptedChanged();
    void isPasswordRequiredChanged();
    void isRoomLockedChanged();
    void roomPasswordChanged();
    void displayNameChanged();
    void conferenceNameChanged();
    void conferenceUrlChanged();
    void isOnHoldChanged();
    void isAudioAvailableChanged();
    void isVideoAvailableChanged();
    void isAudioMutedChanged();
    void isVideoMutedChanged();
    void isHandRaisedChanged();
    void isTileViewChanged();
    void isSharingScreenChanged();
    void isNoiseSuppressionEnabledChanged();
    void isSubtitlesEnabledChanged();
    void videoQualityChanged();
    void ownIdChanged();
    void ownRoleChanged();
    void userAdded(qsizetype index, ConferenceUser *user);
    void userRemoved(qsizetype index, ConferenceUser *user);
    void userRoleChanged(qsizetype index, ConferenceUser *user, ConferenceUser::Role newRole);
    void userChanged(qsizetype index, ConferenceUser *user);
    void usersCleared();
    void numberOfUsersChanged();
    void largeVideoUserChanged();
    void dialInfoReceived(QVariantMap numbers, QString code);
    void participantKnocked(QString id, QString name);
    void knockAnswered(QString id);
};

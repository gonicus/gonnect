#include "JitsiConnector.h"
#include "ChatMessageContentText.h"
#include "NetworkHelper.h"
#include "Notification.h"
#include "ViewHelper.h"
#include "Contact.h"
#include "AuthManager.h"
#include "Theme.h"
#include "HeadsetDeviceProxy.h"
#include "USBDevices.h"
#include "CallHistory.h"
#include "CallHistoryItem.h"
#include "JitsiMediaDevice.h"
#include "AudioManager.h"
#include "VideoManager.h"
#include "SIPAudioDevice.h"
#include "GlobalMuteState.h"
#include "NotificationManager.h"
#include "GlobalInfo.h"
#include "ConferenceUser.h"
#include "DateEventManager.h"
#include "Credentials.h"
#include "GlobalCallState.h"
#include "ChatMessage.h"
#include "ErrorBus.h"
#include "PlatformSession.h"
#include "CertHelper.h"
#include "JitsiVideoBridge.h"
#include "JitsiSession.h"
#include "VideoDecoder.h"

#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QtConcurrent>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace {

// Codecs GOnnect can decode; in order of preference
QStringList decodableVideoCodecs()
{
    QStringList codecs;
    for (const auto codec : { VideoCodec::AV1, VideoCodec::VP9, VideoCodec::VP8 }) {
        if (VideoDecoder::isSupported(codec)) {
            codecs.append(VideoDecoder::codecName(codec));
        }
    }
    return codecs;
}
} // namespace

Q_LOGGING_CATEGORY(lcJitsiConnector, "gonnect.app.JitsiConnector")

#define GONNECT_ASSERT(condition, failMessage)                              \
    if (!(condition)) {                                                     \
        qCCritical(lcJitsiConnector) << "Assertion failed:" << failMessage; \
        return;                                                             \
    }

JitsiConnector::JitsiConnector(QObject *parent) : IConferenceConnector{ parent }
{
    m_chatRoom = new ConferenceChatRoom(this);
    m_videoModel = new ConferenceVideoModel(this);

    connect(this, &JitsiConnector::isInConferenceChanged, this, [this]() {
        if (isInConference()) {
            m_establishedDateTime = QDateTime::currentDateTime();
        } else {
            m_meetingEstablishedEmitted = false;
        }
    });

    connect(this, &IConferenceConnector::ownIdChanged, this,
            &JitsiConnector::checkMeetingEstablished);
    connect(this, &IConferenceConnector::numberOfUsersChanged, this,
            &JitsiConnector::checkMeetingEstablished);

    connect(this, &IConferenceConnector::largeVideoUserChanged, this, [this]() {
        Q_EMIT executeSetLargeVideoUser(m_largeVideoUser ? m_largeVideoUser->id() : "");
    });

    auto &audioManager = AudioManager::instance();
    connect(&audioManager, &AudioManager::captureDeviceIdChanged, this,
            &JitsiConnector::transferAudioManagerDevicesToJitsi);
    connect(&audioManager, &AudioManager::playbackDeviceIdChanged, this,
            &JitsiConnector::transferAudioManagerDevicesToJitsi);

    auto &videoManager = VideoManager::instance();
    connect(&videoManager, &VideoManager::cameraAccessStateChanged, this,
            &JitsiConnector::updateVideoAvailability);
    connect(&videoManager, &VideoManager::devicesChanged, this,
            &JitsiConnector::updateVideoAvailability);

    auto headsetProxy = USBDevices::instance().getHeadsetDeviceProxy();
    connect(headsetProxy, &IHeadsetDevice::hookSwitch, this,
            &JitsiConnector::onHeadsetHookSwitchChanged);

    connect(&GlobalMuteState::instance(), &GlobalMuteState::isMutedChangedWithTag, this,
            [this](bool value, const QString tag) {
                if (m_isOnHold) {
                    return;
                }

                if (!m_muteSync.isOwnEcho(tag) && m_isAudioMuted != value) {
                    toggleMute();
                }
            });

    checkJitsiBackendFeatures();
}

JitsiConnector::~JitsiConnector()
{
    qDeleteAll(m_chatNotifications);
}

bool JitsiConnector::readIsNativeVideoEnabled()
{
    ReadOnlyConfdSettings settings;
    if (!settings.value("jitsi/isNativeVideoEnabled", false).toBool()) {
        return false;
    }

    // Jitsi can send videos that GOnnect cannot show
    if (decodableVideoCodecs().isEmpty()) {
        qCWarning(lcJitsiConnector) << "Native video disabled - no video decoder available";
        return false;
    }
    return true;
}

QString JitsiConnector::ownDisplayName()
{
    return ViewHelper::instance().currentUserName();
}

void JitsiConnector::checkMeetingEstablished()
{
    if (m_meetingEstablishedEmitted || !m_isInConference || m_jitsiId.isEmpty()
        || m_users.size() < 2) {
        return;
    }

    m_meetingEstablishedEmitted = true;
    Q_EMIT ViewHelper::instance().meetingEstablished(m_roomName);
}

void JitsiConnector::setJitsiId(QString id)
{
    qCInfo(lcJitsiConnector) << "Jitsi Meet reports conference" << m_roomName << "joined";
    if (m_jitsiId != id) {
        if (!m_jitsiId.isEmpty()) {
            removeUser(m_jitsiId);
        }

        m_jitsiId = id;

        if (!id.isEmpty()) {
            addUser(id, jitsiDisplayName(), {}, m_isOwnUserAuthenticated);
        }

        Q_EMIT ownIdChanged();
    }
}

void JitsiConnector::setCallHistoryItem(QPointer<CallHistoryItem> callHistoryItem)
{
    m_callHistoryItem = callHistoryItem;
}

void JitsiConnector::apiLoadingFinishedInternal()
{
    m_isApiLoadingFinished = true;

    if (m_isToggleScreenSharePending) {
        m_isToggleScreenSharePending = false;

        // It can sometimes crash the JS API, when the toggleScreenShare command is executed too
        // early. Since there is no reliable event to listen to, a random timer must be used here to
        // defer it such that Jitsi Meet is hopefully ready...
        QTimer::singleShot(2000, this, [this]() { setSharingScreen(true); });
    }

    Q_EMIT isInitializedChanged();
}

void JitsiConnector::setVideoMutedInternal(bool value)
{
    if (m_isVideoMuted != value) {
        m_isVideoMuted = value;
        Q_EMIT isVideoMutedChanged();
        updateVideoCallState();
    }
}

void JitsiConnector::addError(QString type, QString name, QString message, bool isFatal,
                              QVariantMap details)
{
    qCCritical(lcJitsiConnector) << "Received error from Jitsi Meet" << type << name << message
                                 << "fatal:" << isFatal << "details:" << details;
}

void JitsiConnector::addIncomingMessage(QString fromId, QString nickName, QString message,
                                        QDateTime stamp, bool isPrivateMessage, bool isFromHistory)
{
    qCInfo(lcJitsiConnector) << "Received chat message"
                             << "from" << fromId << nickName << "at" << stamp
                             << "as private message:" << isPrivateMessage
                             << "is from history:" << isFromHistory << ":" << message;

    ChatMessage::Flags flags = ChatMessage::Flag::Unknown;
    if (isPrivateMessage) {
        flags |= ChatMessage::Flag::PrivateMessage;
    }
    if (fromId == ownId()) {
        flags |= ChatMessage::Flag::OwnMessage;
    }

    auto msgObj = new ChatMessage("", fromId, nickName, new ChatMessageContentText(message), stamp,
                                  m_chatRoom, flags);
    m_chatRoom->addMessage(msgObj);

    // No notifications for all the messages that existed before entering the conference
    if (isFromHistory) {
        return;
    }

    // System notification
    AppSettings settings;
    if (settings.value("generic/jitsiChatAsNotifications", true).toBool()
        && !PlatformSession::instance().isScreenShareActive()) {

        const QString sender = nickName.isEmpty() ? fromId : nickName;
        const auto title = tr("[%1] Message from %2").arg(conferenceName(), sender);
        auto notification =
                new Notification(title, message, Notification::Priority::normal, true, this);
        notification->setIcon(":/icons/gonnect.svg");

        m_chatNotifications.append(notification);
        NotificationManager::instance().add(notification);

        QObject::connect(notification, &Notification::actionInvoked,
                         []() { Q_EMIT ViewHelper::instance().showConferenceChat(); });
    }
}

QString JitsiConnector::jitsiHtmlInternal()
{
    QFile js(QStringLiteral(":/qtwebchannel/qwebchannel.js"));
    if (!js.open(QIODevice::ReadOnly)) {
        qCCritical(lcJitsiConnector) << "cannot read qwebchannel.js:" << js.errorString();
        return {};
    }

    const QString qwebchannelJs = QString::fromUtf8(js.readAll());
    return QString(R"""(
<!DOCTYPE html>
<html>
<head>
  <script type="text/javascript">%1</script>
  <script src="%2/external_api.js" onerror="console.error('Failed to load external_api.js from' + this.src)"></script>
  <style type="text/css">
    html, body {
      height: 100%;
      margin: 0;
    }

    iframe { display: block; }

    #meet {
      height: 100%;
    }

  </style>
</head>
<body>
  <div id="meet"></div>
</body>
</html>
)""")
            .arg(qwebchannelJs, GlobalInfo::instance().jitsiUrl());
}

QString JitsiConnector::jitsiJavascriptInternal()
{
    const auto defaultName = tr("Unnamed user");
    auto &authManager = AuthManager::instance();

    AppSettings settings;
    const bool persistedTileView = settings.value("jitsi/tileView", false).toBool();

    // Codecs GOnnect can decode
    const auto codecs =
            QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(decodableVideoCodecs()))
                                      .toJson(QJsonDocument::Compact));
    const QString nativeVideoConfig = m_isNativeVideoEnabled ? QStringLiteral(R"(
        "videoQuality.codecPreferenceOrder": %1,
        "videoQuality.disabledCodec": "H264",
        "p2p.codecPreferenceOrder": %1,
        "whiteboard.enabled": false,)")
                                                                       .arg(codecs)
                                                             : QString();

    return QString(R"""(
const options = {
    roomName: '%5',
    jwt: '%2',
    parentNode: document.querySelector('#meet'),
    lang: 'de',
    height: '100%',
    width: '100%',
    userInfo: {
        displayName: "%3"
    },
    configOverwrite: {
        defaultRemoteDisplayName: "%6",
        disableReactions: true,
        disableModeratorIndicator: true,
        disablePolls: true,
        disableProfile: true,
        disableResponsiveTiles: true,
        disableTileView: true,
        disableTileEnlargement: true,
        enableNoisyMicDetection: false,
        hideConferenceSubject: true,
        hideConferenceTimer: true,
        hideUsersStats: true,
        mainToolbarButtons: [],
        notifications: [],
        "prejoinConfig.enabled": false,
        readOnlyName: true,
        "recordingService.enabled": false,
        startAudioOnly: false,
        startWithVideoMuted: %7,
        "screenshotCapture.enabled": false,
        "screenShareSettings.desktopSystemAudio": "exclude",
        "tileView.disabled": false,
        toolbarButtons: [],
        %9
    },
    interfaceConfigOverwrite: {
        APP_NAME: "GOnnect",
        DEFAULT_BACKGROUND: "%4",
        DISABLE_DOMINANT_SPEAKER_INDICATOR: true,
        RECENT_LIST_ENABLED: false,
        SETTINGS_SECTIONS: [],
        SHOW_JITSI_WATERMARK: false,
        VIDEO_QUALITY_LABEL_DISABLED: true,
    }
}

let myUserId = ""
let jitsiUrl = "%1"

if (jitsiUrl.startsWith("https://")) {
    jitsiUrl = jitsiUrl.slice(8)
}

const api = new JitsiMeetExternalAPI(jitsiUrl, options)

let jitsiConn = null


new QWebChannel(qt.webChannelTransport, function(channel) {
    jitsiConn = channel.objects.jitsiConn

    // Listeners to JitsiConnector

    jitsiConn.chatRoom().then(
        chatRoom => {
            chatRoom.sendMessageRequested.connect(msg => {
                api.executeCommand("sendChatMessage", msg)
            })
        }
    ).catch(err => {
        throw new Error("Unable to receive chat room object:", err)
    })

    jitsiConn.executePasswordCommand.connect(pw => {
        api.executeCommand("password", pw)
    })

    jitsiConn.executeLeaveRoomCommand.connect(() => {
        api.executeCommand("hangup")
    })

    jitsiConn.executeEndConferenceCommand.connect(() => {
        api.executeCommand("endConference")
    })

    jitsiConn.executeToggleAudioCommand.connect(() => {
        api.executeCommand("toggleAudio")
    })

    jitsiConn.executeToggleVideoCommand.connect(() => {
        api.executeCommand("toggleVideo")
    })

    jitsiConn.executeToggleShareScreenCommand.connect(() => {
        api.executeCommand("toggleShareScreen")
    })

    jitsiConn.executeToggleTileViewCommand.connect(() => {
        api.executeCommand("toggleTileView")
    })

    jitsiConn.executeToggleRaiseHandCommand.connect(() => {
        api.executeCommand("toggleRaiseHand")
    })

    jitsiConn.executeToggleSubtitlesCommand.connect(() => {
        api.executeCommand("toggleSubtitles")
    })

    jitsiConn.executeToggleWhiteboardCommand.connect(() => {
        api.executeCommand("toggleWhiteboard")
    })

    jitsiConn.executeSetNoiseSupressionCommand.connect((value) => {
        api.executeCommand("setNoiseSuppressionEnabled", { enabled: value })
    })

    jitsiConn.executeAnswerKnockingParticipant.connect((id, approved) => {
        api.executeCommand("answerKnockingParticipant", id, approved)
    })

    jitsiConn.executeSetAudioInputDeviceCommand.connect((deviceId) => {
        api.getCurrentDevices().then(devices => {
            if (devices?.audioInput?.deviceId !== deviceId) {
                api.setAudioInputDevice(undefined, deviceId)
            }
        })
    })

    jitsiConn.executeSetAudioOutputDeviceCommand.connect((deviceId) => {
        api.getCurrentDevices().then(devices => {
            if (devices?.audioOutput?.deviceId !== deviceId) {
                api.setAudioOutputDevice(undefined, deviceId)
            }
        })

    })

    jitsiConn.executeToggleVirtualBackgroundDialogCommand.connect(() => {
        api.executeCommand("toggleVirtualBackgroundDialog")
    })

    jitsiConn.executeSetLargeVideoUser.connect(id => {
        api.executeCommand("setLargeVideoParticipant", id)
    })

    jitsiConn.executeKickUserCommand.connect(id => {
        api.executeCommand("kickParticipant", id)
    })

    jitsiConn.executeGrantModeratorCommand.connect(id => {
        api.executeCommand("grantModerator", id)
    })

    jitsiConn.executeMuteAllCommand.connect(id => {
        api.executeCommand("muteEveryone", "audio")
    })

    jitsiConn.executeSetLobbyEnabledCommand.connect(enabled => {
        api.executeCommand("toggleLobby", enabled)
    })

    jitsiConn.executeSetVideoQualityCommand.connect(value => {
        api.executeCommand("setVideoQuality", value)
    })

    jitsiConn.executeSetAudioOnlyCommand.connect(isAudioOnly => {
        api.executeCommand("setAudioOnly", isAudioOnly)
    })

    // Initial function calls on API

    api.isVideoAvailable().then(available => {
        jitsiConn.setVideoAvailableInternal(available)
    })

    jitsiConn.apiLoadingFinishedInternal()
})

api.addListener("videoConferenceJoined", data => {
    myUserId = data.id
    jitsiConn.setJitsiId(myUserId)

    api.executeCommand("setTileView", %8)

    api.getRoomsInfo().then(data => {
        for (const room of data.rooms) {
            if (room.isMainRoom) {
                for (const user of room.participants) {
                    jitsiConn.setUserRole(user.id, user.role)
                }
            }
        }
    })

    jitsiConn.setVideoQualityInternal(api.getVideoQuality())

    if (typeof api.isLobbyEnabled === "function") {
        api.isLobbyEnabled().then(enabled => {
            jitsiConn.setIsLobbyEnabledInternal(!!enabled)
        })
    }
})

api.addListener("videoConferenceLeft", () => {
    jitsiConn.leaveConference()
})

api.addListener("audioMuteStatusChanged", data => {
    jitsiConn.setAudioMuted(data.muted)
})

api.addListener("videoAvailabilityChanged", data => {
    jitsiConn.setVideoAvailableInternal(data.available)

    // Camera labels known after access grant
    if (!data.muted) {
        api.getAvailableDevices().then(availableDevices => {
            jitsiConn.setJitsiDevices(availableDevices)
        })
    }
})

api.addListener("videoMuteStatusChanged", data => {
    jitsiConn.setVideoMutedInternal(data.muted)
})

api.addListener("screenSharingStatusChanged", data => {
    jitsiConn.setIsSharingScreenInternal(data.on)
})

api.addListener("tileViewChanged", data => {
    jitsiConn.setIsTileViewInternal(data.enabled)
})

api.addListener("deviceListChanged", data => {
    api.getAvailableDevices().then(availableDevices => {
        jitsiConn.setJitsiDevices(availableDevices)
    })
})

api.addListener("participantJoined", data => {
    jitsiConn.addUser(data.id, data.displayName)
})
api.addListener("participantLeft", data => {
    jitsiConn.removeUser(data.id)
})
api.addListener("participantRoleChanged", data => {
    jitsiConn.setUserRole(data.id, data.role)
})

api.addListener("errorOccurred", data => {
    jitsiConn.addError(data.type, data.name, data.message, !!data.isFatal, data?.details ?? {})
})

api.addListener("incomingMessage", data => {
    const stamp = data.stamp ?? new Date()
    jitsiConn.addIncomingMessage(data.from, data.nick, data.message, stamp, data.privateMessage)
})

api.addListener("passwordRequired", data => {
    jitsiConn.onPasswordRequired()
})

api.addListener("knockingParticipant", data => {
    jitsiConn.addKnockingParticipant(data.participant.id, data.participant.name)
})

api.addListener("raiseHandUpdated", data => {
    if (data.id === myUserId) {
        jitsiConn.setIsHandRaisedInternal(!!data.handRaised)
    }
})

api.addListener("lobbyModeChanged", data => {
    jitsiConn.setIsLobbyEnabledInternal(!!data.enabled)
})

api.addListener("transcribingStatusChanged", data => {
    console.debug("setTranscriptionActive", data.on)
    jitsiConn.setTranscriptionActive(data.on)
})

api.addListener("transcriptionChunkReceived", data => {
    console.debug("received transcription chunk:", JSON.stringify(data))

    // data seems to be in a sub-object depending on Jitsi version
    const chunk = data.data ?? data

    jitsiConn.addTranscriptionChunk(
        chunk.messageID,
        chunk.participant?.id ?? "",
        chunk.participant?.name ?? "",
        chunk.participant?.avatarUrl ?? "",
        chunk.language,
        chunk.final,
        chunk.stable,
        chunk.unstable
    )
})

)""")
            .arg(GlobalInfo::instance().jitsiUrl(), // %1
                 authManager.isJitsiAuthRequired() ? authManager.jitsiTokenForRoom(m_roomName)
                                                   : QByteArray(), // %2
                 ownDisplayName(), // %3
                 Theme::instance().backgroundColor().name(), // %4
                 m_roomName, // %5
                 defaultName // %6
                 )
            .arg(!m_startWithVideo) // %7
            .arg(persistedTileView) // %8
            .arg(nativeVideoConfig); // %9
}

QString JitsiConnector::remoteVideoScriptInternal()
{
    if (!m_isNativeVideoEnabled) {
        return {};
    }

    if (!ensureVideoBridge()) {
        return {};
    }

    QFile script(QStringLiteral(":/webengine/gonnectRemoteVideo.js"));
    if (!script.open(QIODevice::ReadOnly)) {
        qCCritical(lcJitsiConnector) << "Cannot read remove video script:" << script.errorString();
        return {};
    }

    const QJsonObject config{
        { "endpoint", m_videoBridge->endpoint().toString() },
        { "token", m_videoBridge->token() },
        { "isSessionPage", m_isLibJitsiMeetEnabled },
    };

    return QString::fromUtf8(script.readAll())
            .replace(QStringLiteral("__GONNECT_REMOTE_VIDEO_CONFIG__"),
                     QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact)));
}

QString JitsiConnector::sessionHtmlInternal()
{
    if (!m_isLibJitsiMeetEnabled || !ensureVideoBridge()) {
        return {};
    }

    if (!m_session) {
        m_session = new JitsiSession(this, m_videoBridge, this);
    }

    QFile script(QStringLiteral(":/webengine/gonnectJitsiSession.js"));
    if (!script.open(QIODevice::ReadOnly)) {
        qCCritical(lcJitsiConnector) << "Cannot read session script:" << script.errorString();
        return {};
    }

    auto &authManager = AuthManager::instance();
    const QString jwt = authManager.isJitsiAuthRequired()
            ? QString::fromUtf8(authManager.jitsiTokenForRoom(m_roomName))
            : QString();

    m_isOwnUserAuthenticated = !jwt.isEmpty();

    const QJsonObject config{
        { "endpoint", m_videoBridge->endpoint().toString() },
        { "token", m_videoBridge->token() },
        { "roomName", m_roomName },
        { "jwt", jwt },
        { "displayName", ownDisplayName() },
        { "isAudioMuted", m_isOnHold || GlobalMuteState::instance().isMuted() },
        { "videoCodecs", QJsonArray::fromStringList(decodableVideoCodecs()) },
    };

    const auto configJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact))
                                    // Encoding: prevent "<" from ending script
                                    .replace(QLatin1Char('<'), QStringLiteral("\\u003c"));

    const auto source = QString::fromUtf8(script.readAll())
                                .replace(QStringLiteral("__GONNECT_SESSION_CONFIG__"), configJson);

    return QStringLiteral(R"(<!DOCTYPE html>
<html>
<head>
    <script src="%1/config.js"></script>
    <script src="%1/libs/lib-jitsi-meet.min.js"></script>
    <script>%2</script>
</head>
</html>
)")
            .arg(GlobalInfo::instance().jitsiUrl(), // %1
                 source // %2
            );
}

void JitsiConnector::toggleMute()
{
    m_didExecuteAudioMuteToggle = true;
    Q_EMIT executeToggleAudioCommand();
}

void JitsiConnector::checkJitsiBackendFeatures()
{
    auto manager = new QNetworkAccessManager(this);

    QNetworkRequest request;

    // SSL config
    QSslConfiguration sslConfig = QSslConfiguration::defaultConfiguration();
    ReadOnlyConfdSettings settings;
    if (!settings.value("generic/verifyServer", true).toBool()) {
        sslConfig.setPeerVerifyMode(QSslSocket::PeerVerifyMode::VerifyNone);
    }
    sslConfig.addCaCertificates(CertHelper::instance().caCerts());
    request.setSslConfiguration(sslConfig);

    request.setUrl(QUrl(QString("%1/config.js").arg(GlobalInfo::instance().jitsiUrl())));

    // Result handlers
    auto reply = manager->get(request);
    connect(reply, &QNetworkReply::errorOccurred, this, [](QNetworkReply::NetworkError err) {
        qCCritical(lcJitsiConnector) << "Error on fetching config js:" << err;
    });
    connect(reply, &QNetworkReply::sslErrors, this, [](const QList<QSslError> &errors) {
        qCCritical(lcJitsiConnector) << "SSL errors on fetching config js:";
        for (const auto &err : errors) {
            qCCritical(lcJitsiConnector) << "  " << err.errorString();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [reply, this]() {
        static const QRegularExpression whiteboardRegex(
                R"(whiteboard\s*(?:=|:)\s*{[^}]*?enabled\s*:\s*true)");
        static const QRegularExpression transcriptionRegex(
                R"(transcription\s*(?:=|:)\s*{[^}]*?enabled\s*:\s*true)");
        static const QRegularExpression etherpadRegex(R"(etherpad_base\s*(?:=|:)\s*['"])");
        static const QRegularExpression dialInConfCodeUrl(
                R"(dialInConfCodeUrl\s*(?:=|:)\s*['"](?<url>.*)['"])");
        static const QRegularExpression dialInNumbersUrl(
                R"(dialInNumbersUrl\s*(?:=|:)\s*['"](?<url>.*)['"])");

        const auto txt = reply->readAll();

        setHasWhiteboard(whiteboardRegex.match(txt).hasMatch());
        setHasTextpad(etherpadRegex.match(txt).hasMatch());
        setHasTranscription(transcriptionRegex.match(txt).hasMatch());

        const auto dialInConfCodeUrlMatch = dialInConfCodeUrl.match(txt);
        if (dialInConfCodeUrlMatch.hasMatch()) {
            m_dialInConfCodeUrl = dialInConfCodeUrlMatch.captured("url");
        }

        const auto dialInNumbersUrlMatch = dialInNumbersUrl.match(txt);
        if (dialInNumbersUrlMatch.hasMatch()) {
            m_dialInNumbersUrl = dialInNumbersUrlMatch.captured("url");
        }

        if (hasDialIn()) {
            Q_EMIT hasDialInChanged();
        }

        reply->deleteLater();
    });
}

void JitsiConnector::setHasWhiteboard(bool value)
{
    if (hasCapability(Capability::Whiteboard) && m_hasWhiteboard != value) {
        m_hasWhiteboard = value;
        Q_EMIT hasWhiteboardChanged();
    }
}

void JitsiConnector::setHasTextpad(bool value)
{
    if (hasCapability(Capability::Textpad) && m_hasTextpad != value) {
        m_hasTextpad = value;
        Q_EMIT hasTextpadChanged();
    }
}

void JitsiConnector::setHasTranscription(bool value)
{
    if (hasCapability(Capability::Transcription) && m_hasTranscription != value) {
        m_hasTranscription = value;
        Q_EMIT hasTranscriptionChanged();
    }
}

void JitsiConnector::setLargeVideoUserById(const QString &id)
{
    for (const auto user : std::as_const(m_users)) {
        if (user->id() == id) {
            setLargeVideoUser(user);
            return;
        }
    }
    setLargeVideoUser(nullptr);
}

void JitsiConnector::setTranscriptionActive(bool value)
{
    qCDebug(lcJitsiConnector) << "setTranscriptionActive" << value;

    if (m_isTranscriptionActive != value) {
        m_isTranscriptionActive = value;
        Q_EMIT isTranscriptionActiveChanged();
    }
}

void JitsiConnector::addTranscriptionChunk(const QString &messageId, const QString &participantId,
                                           const QString &participantName,
                                           const QString &participantAvatarUrl,
                                           const QString &language, const QString &finalText,
                                           const QString &stableText, const QString &unstableText)
{
    if (messageId.isEmpty()) {
        qCWarning(lcJitsiConnector) << "Cannot add transcription chunk with empty messageId";
        return;
    }

    Q_UNUSED(participantAvatarUrl)
    Q_UNUSED(language)

    const QString messageText = finalText.isEmpty() ? (stableText + unstableText) : finalText;
    auto *newContent = new ChatMessageContentText(messageText);
    auto *msg = m_transcriptionMessageLookup.value(messageId, nullptr);

    if (msg) {
        // Update existing message
        msg->setContent(newContent);
        Q_EMIT m_chatRoom->chatMessageContentChanged(m_chatRoom->indexOfMessage(msg), msg);

    } else {
        // Create new message
        const ConferenceUser *resolvedUser = findUserById(participantId);
        QString userName;
        if (resolvedUser) {
            userName = resolvedUser->displayName();
        }
        if (userName.isEmpty()) {
            userName = participantName;
        }
        if (userName.isEmpty()) {
            userName = tr("Unknown user");
        }

        msg = new ChatMessage("", participantId, userName, newContent, QDateTime::currentDateTime(),
                              m_chatRoom, ChatMessage::Flag::Transcription);
        m_transcriptionMessageLookup.insert(messageId, msg);
        m_chatRoom->addMessage(msg);
    }
}

void JitsiConnector::setIsInConference(bool value)
{
    if (m_isInConference != value) {
        m_isInConference = value;
        Q_EMIT isInConferenceChanged();

        if (value) {
            addCallState(ICallState::State::CallActive | ICallState::State::AudioActive);
            updateVideoCallState();
            auto &globalMute = GlobalMuteState::instance();

            if (m_isAudioMuted != globalMute.isMuted()) {
                toggleMute();
            }
        } else {
            setCallState(ICallState::State::Idle);

            m_passwordAlreadyRequested = false;

            qDeleteAll(m_chatNotifications);
            m_chatNotifications.clear();

            setLargeVideoUser(nullptr);
            m_users.clear();
            Q_EMIT usersCleared();
        }
    }
}

void JitsiConnector::setIsPasswordRequired(bool value)
{
    if (m_isPasswordRequired != value) {
        m_isPasswordRequired = value;
        Q_EMIT isPasswordRequiredChanged();
    }
}

void JitsiConnector::setRoomPassword(QString value)
{
    if (ownRole() != ConferenceUser::Role::Moderator) {
        qCWarning(lcJitsiConnector)
                << "Cannot set room password because only moderators are allowed to do that";
        return;
    }

    QString authGroup = "jitsiRoomPasswords/" + m_roomName;

    Credentials::instance().set(
            authGroup, value,
            [this, value, authGroup](QKeychain::Error error, const QString &,
                                     const QString &message) {
                if (error == QKeychain::NoError) {
                    Q_EMIT executePasswordCommand(value);

                    if (m_roomPassword != value) {
                        m_roomPassword = value;
                        Q_EMIT roomPasswordChanged();
                    }

                    setIsRoomLockedInternal(!value.isEmpty());
                } else {
                    ErrorBus::instance().error(
                            tr("Failed to persist room password: %1").arg(message));
                }
            });
}

void JitsiConnector::updateVideoCallState()
{
    if (m_isInConference && isVideoAvailable() && !m_isVideoMuted) {
        addCallState(ICallState::State::VideoActive);
    } else {
        removeCallState(ICallState::State::VideoActive);
    }
}

JitsiMediaDevice *JitsiConnector::createJitsiMediaDevice(const QVariantMap &deviceMap)
{
    if (!deviceMap.contains("deviceId") || !deviceMap.contains("groupId")
        || !deviceMap.contains("kind") || !deviceMap.contains("label")) {
        qCCritical(lcJitsiConnector) << "Keys missing in json object";
        return nullptr;
    }

    JitsiMediaDevice::Type type = JitsiMediaDevice::Type::Unknown;
    const auto typeStr = deviceMap.value("kind").toString();
    if (typeStr == "audioinput") {
        type = JitsiMediaDevice::Type::AudioInput;
    } else if (typeStr == "audiooutput") {
        type = JitsiMediaDevice::Type::AudioOutput;
    } else if (typeStr == "videoinput") {
        type = JitsiMediaDevice::Type::VideoInput;
    } else {
        qCCritical(lcJitsiConnector) << "Unkown device type:" << typeStr;
        return nullptr;
    }

    JitsiMediaDevice *device = new JitsiMediaDevice(deviceMap.value("deviceId").toString(),
                                                    deviceMap.value("groupId").toString(), type,
                                                    deviceMap.value("label").toString(), this);
    return device;
}

JitsiMediaDevice *JitsiConnector::findDevice(const QList<JitsiMediaDevice *> &deviceList,
                                             const QString &deviceId) const
{
    for (const auto device : deviceList) {
        if (device->deviceId() == deviceId) {
            return device;
        }
    }
    return nullptr;
}

void JitsiConnector::setVideoAvailableInternal(bool value)
{
    if (m_isVideoAvailable != value) {
        m_isVideoAvailable = value;
        Q_EMIT isVideoAvailableChanged();
        updateVideoCallState();
    }
}

void JitsiConnector::setIsSharingScreenInternal(bool value)
{
    if (m_isSharingScreen != value) {
        m_isSharingScreen = value;
        Q_EMIT isSharingScreenChanged();
    }
}

void JitsiConnector::setIsTileViewInternal(bool value)
{
    if (m_isTileView != value) {
        m_isTileView = value;
        Q_EMIT isTileViewChanged();
    }
}

void JitsiConnector::setIsHandRaisedInternal(bool value)
{
    if (m_isHandRaised != value) {
        m_isHandRaised = value;
        Q_EMIT isHandRaisedChanged();
    }
}

void JitsiConnector::setIsLobbyEnabledInternal(bool value)
{
    if (m_isLobbyEnabled != value) {
        m_isLobbyEnabled = value;
        Q_EMIT isLobbyEnabledChanged();
    }
}

void JitsiConnector::setIsRoomLockedInternal(bool value)
{
    if (m_isRoomLocked == value) {
        return;
    }

    m_isRoomLocked = value;
    Q_EMIT isRoomLockedChanged();

    // Ignore old remembered password
    if (!value && !m_roomPassword.isEmpty()) {
        m_roomPassword.clear();
        Q_EMIT roomPasswordChanged();
    }
}

void JitsiConnector::setIsWaitingInLobbyInternal(bool value)
{
    if (m_isWaitingInLobby != value) {
        m_isWaitingInLobby = value;
        Q_EMIT isWaitingInLobbyChanged();
    }
}

void JitsiConnector::setIsConnectionInterruptedInternal(bool value)
{
    if (m_isConnectionInterrupted != value) {
        m_isConnectionInterrupted = value;
        Q_EMIT isConnectionInterruptedChanged();
    }
}

void JitsiConnector::setIsNoiseSuppressionEnabledInternal(bool value)
{
    if (m_isNoiseSupression != value) {
        m_isNoiseSupression = value;
        Q_EMIT isNoiseSuppressionEnabledChanged();
    }
}

void JitsiConnector::removeKnockingParticipant(const QString &id)
{
    if (m_knockedIds.remove(id)) {
        Q_EMIT knockAnswered(id);
    }
}

void JitsiConnector::onPasswordRequired()
{
    // First password request - check for persisted password
    if (!m_passwordAlreadyRequested) {
        m_passwordAlreadyRequested = true;

        QString authGroup = "jitsiRoomPasswords/" + m_roomName;

        Credentials::instance().get(
                authGroup,
                [this, authGroup](QKeychain::Error error, const QString &secret, const QString &) {
                    if (error == QKeychain::NoError) {
                        if (!secret.isEmpty()) {
                            enterPassword(secret, false);
                            return;
                        }
                    }

                    setIsPasswordRequired(true);
                });
    } else {
        setIsPasswordRequired(true);
    }
}

void JitsiConnector::setVideoQuality(VideoQuality quality)
{
    if (quality == VideoQuality::AudioOnly) {
        Q_EMIT executeSetAudioOnlyCommand(true);
    } else {
        if (m_videoQuality == VideoQuality::AudioOnly) {
            Q_EMIT executeSetAudioOnlyCommand(false);
        }

        Q_EMIT executeSetVideoQualityCommand(maxVideoHeight(quality));
    }

    if (m_videoQuality != quality) {
        m_videoQuality = quality;
        Q_EMIT videoQualityChanged();
    }
}

void JitsiConnector::setVideoQualityInternal(uint quality)
{
    VideoQuality conv = VideoQuality::AudioOnly;

    if (quality >= 2160) {
        conv = VideoQuality::Maximum;
    } else if (quality >= 720) {
        conv = VideoQuality::High;
    } else if (quality >= 360) {
        conv = VideoQuality::Average;
    } else if (quality >= 180) {
        conv = VideoQuality::Low;
    }

    if (m_videoQuality != conv) {
        m_videoQuality = conv;
        Q_EMIT videoQualityChanged();
    }
}

void JitsiConnector::showVirtualBackgroundDialog()
{
    Q_EMIT executeToggleVirtualBackgroundDialogCommand();
}

void JitsiConnector::addUser(const QString &id, const QString &displayName, const QString &email,
                             bool isAuthenticated)
{
    qCDebug(lcJitsiConnector).noquote().nospace()
            << "Adding user " << displayName << " (" << id << ")";

    // Find insert index
    qsizetype i = 0;

    for (; i < m_users.size(); ++i) {
        if (displayName.localeAwareCompare(m_users.at(i)->displayName()) < 0) {
            break;
        }
    }

    if (m_knockedIds.remove(id)) {
        Q_EMIT knockAnswered(id);
    }

    auto user = new ConferenceUser(id, displayName, ConferenceUser::Role::User, email,
                                   isAuthenticated, this);
    m_users.insert(i, user);
    Q_EMIT userAdded(i, user);
    Q_EMIT numberOfUsersChanged();

    addRoomMessage(tr("%1 has joined the conference").arg(displayName));
}

void JitsiConnector::removeUser(const QString &id)
{
    for (qsizetype i = 0; i < m_users.size(); ++i) {
        if (m_users.at(i)->id() == id) {
            auto user = m_users.at(i);
            const QString displayName = user->displayName();

            qCDebug(lcJitsiConnector).noquote().nospace()
                    << "Removing user " << displayName << " (" << id << ")";

            m_users.removeAt(i);
            if (m_largeVideoUser == user) {
                setLargeVideoUser(nullptr);
            }

            addRoomMessage(tr("%1 has left the conference").arg(displayName));

            if (m_knockedIds.remove(id)) {
                Q_EMIT knockAnswered(id);
            }

            Q_EMIT userRemoved(i, user);
            Q_EMIT numberOfUsersChanged();

            return;
        }
    }
}

void JitsiConnector::setUserRole(const QString &id, const QString &roleString)
{
    using Role = ConferenceUser::Role;

    Role role = Role::None;
    if (roleString == "moderator") {
        role = Role::Moderator;
    } else if (roleString == "user") {
        role = Role::User;
    }

    setUserRole(id, role);
}

void JitsiConnector::setUserRole(const QString &id, ConferenceUser::Role role)
{
    if (id == m_jitsiId) {
        if (m_ownRole != role) {
            qCInfo(lcJitsiConnector)
                    << "Own role changed to" << ConferenceUser::userRoleToString(role);
            m_ownRole = role;
            Q_EMIT ownRoleChanged();
        }
    }

    for (qsizetype i = 0; i < m_users.size(); ++i) {
        auto &user = m_users[i];

        if (user->id() == id) {
            user->setRole(role);

            qCInfo(lcJitsiConnector).noquote().nospace()
                    << "Jitsi user " << user->displayName() << " (" << id << ") got new role "
                    << ConferenceUser::userRoleToString(role);

            Q_EMIT userRoleChanged(i, user, role);
            return;
        }
    }

    qCWarning(lcJitsiConnector).noquote()
            << "Jitsi user" << id << "got new role" << ConferenceUser::userRoleToString(role)
            << "but could not be found in user list - ignoring";
}

void JitsiConnector::setUserDisplayName(const QString &id, const QString &displayName)
{
    updateUser(id, [&displayName](ConferenceUser &user) { user.setDisplayName(displayName); });
}

void JitsiConnector::setUserAudioMuted(const QString &id, bool isMuted)
{
    updateUser(id, [isMuted](ConferenceUser &user) { user.setAudioMuted(isMuted); });
}

void JitsiConnector::setUserVideoMuted(const QString &id, bool isMuted)
{
    updateUser(id, [isMuted](ConferenceUser &user) { user.setVideoMuted(isMuted); });
}

void JitsiConnector::setUserHandRaisedDateTime(const QString &id, const QDateTime &dateTime)
{
    updateUser(id, [&dateTime](ConferenceUser &user) { user.setHandRaisedDateTime(dateTime); });
}

void JitsiConnector::setDominantSpeakerById(const QString &id)
{
    for (qsizetype i = 0; i < m_users.size(); ++i) {
        const auto user = m_users.at(i);
        const bool isDominantSpeaker = user->id() == id;

        if (user->isDominantSpeaker() != isDominantSpeaker) {
            user->setDominantSpeaker(isDominantSpeaker);
            Q_EMIT userChanged(i, user);
        }
    }
}

void JitsiConnector::muteAll()
{
    if (ownRole() != ConferenceUser::Role::Moderator) {
        qCWarning(lcJitsiConnector) << "Only moderators can mute all";
        return;
    }
    Q_EMIT executeMuteAllCommand();
}

void JitsiConnector::setLobbyEnabled(bool enabled)
{
    if (ownRole() != ConferenceUser::Role::Moderator) {
        qCWarning(lcJitsiConnector) << "Only moderators can change lobby mode";
        return;
    }

    if (m_isLobbyEnabled != enabled) {
        Q_EMIT executeSetLobbyEnabledCommand(enabled);
    }
}

void JitsiConnector::setJitsiDevices(const QVariantMap availableDevices)
{
    qDeleteAll(m_audioInputDevices);
    m_audioInputDevices.clear();

    qDeleteAll(m_audioOutputDevices);
    m_audioOutputDevices.clear();

    const auto audioInputMap = availableDevices.value("audioInput", {}).toList();
    for (const auto &mapEntry : audioInputMap) {
        if (auto deviceObj = createJitsiMediaDevice(mapEntry.toMap())) {
            m_audioInputDevices.append(deviceObj);
        }
    }

    const auto audioOutputMap = availableDevices.value("audioOutput", {}).toList();
    for (const auto &mapEntry : audioOutputMap) {
        if (auto deviceObj = createJitsiMediaDevice(mapEntry.toMap())) {
            m_audioOutputDevices.append(deviceObj);
        }
    }

    // Video input is always the GOnnect camera (gonnectCamera.js), selected via VideoManager
    qCInfo(lcJitsiConnector) << "Found" << m_audioInputDevices.size() << "audio input and"
                             << m_audioOutputDevices.size() << "audio output devices in Jitsi";

    transferAudioManagerDevicesToJitsi();
}

void JitsiConnector::addKnockingParticipant(QString id, QString name)
{
    if (ownRole() != ConferenceUser::Role::Moderator) {
        return;
    }

    if (!m_knockedIds.contains(id)) {
        m_knockedIds.insert(id);
        Q_EMIT participantKnocked(id, name);
    }
}

void JitsiConnector::answerKnockingParticipant(const QString &id, bool approved)
{
    if (m_knockedIds.remove(id)) {
        Q_EMIT executeAnswerKnockingParticipant(id, approved);
        Q_EMIT knockAnswered(id);
    }
}

SIPAudioDevice *JitsiConnector::jitsiToSipDevice(const JitsiMediaDevice *jitsiDevice) const
{
    if (!jitsiDevice) {
        return nullptr;
    }

    bool isInput = false;

    switch (jitsiDevice->type()) {
    case JitsiMediaDevice::Type::Unknown:
    case JitsiMediaDevice::Type::VideoInput:
        qCWarning(lcJitsiConnector) << "Can only map audio devices";
        return nullptr;
    case JitsiMediaDevice::Type::AudioInput:
        isInput = true;
        break;
    case JitsiMediaDevice::Type::AudioOutput:
        isInput = false;
        break;
    }

    const auto audioManagerDevices = AudioManager::instance().devices();
    const auto devName = jitsiDevice->label();
    const auto isDefault = jitsiDevice->deviceId() == "default";

    for (auto dev : audioManagerDevices) {
        if (isDefault && dev->isDefault() && dev->isInput() == isInput) {
            return dev;
        }
        if (!isDefault && dev->isInput() == isInput && dev->name() == devName) {
            return dev;
        }
    }
    return nullptr;
}

JitsiMediaDevice *JitsiConnector::sipToJitsiDevice(const SIPAudioDevice *sipDevice) const
{
    if (!sipDevice) {
        return nullptr;
    }

    const auto &devices = sipDevice->isInput() ? m_audioInputDevices : m_audioOutputDevices;
    const auto devName = sipDevice->name();
    const auto isDefault = sipDevice->isDefault();

    for (auto dev : devices) {
        if (isDefault && dev->deviceId() == "default") {
            return dev;
        }
        if (!isDefault && dev->label() == devName) {
            return dev;
        }
    }

    return nullptr;
}

void JitsiConnector::addRoomMessage(QString message, QDateTime stamp)
{
    qCInfo(lcJitsiConnector) << "Adding room 'chat' message at" << stamp << ":" << message;
    m_chatRoom->addMessage(new ChatMessage("", "room", "", new ChatMessageContentText(message),
                                           stamp, m_chatRoom, ChatMessage::Flag::SystemMessage));
}

QString JitsiConnector::jitsiDisplayName() const
{
    const Contact *currUser = ViewHelper::instance().currentUser();
    if (currUser) {
        return currUser->name();
    }

    AppSettings settings;
    return settings.value("jitsi/displayName").toString();
}

ConferenceUser *JitsiConnector::findUserById(const QString &userId) const
{
    if (userId.isEmpty()) {
        return nullptr;
    }

    for (auto *user : std::as_const(m_users)) {
        if (user->id() == userId) {
            return user;
        }
    }
    return nullptr;
}

void JitsiConnector::selectAudioInputDevice(const QString &deviceId)
{
    auto device = findDevice(m_audioInputDevices, deviceId);
    if (!device) {
        qCCritical(lcJitsiConnector) << "Unkown device for id" << deviceId;
        return;
    }

    Q_EMIT executeSetAudioInputDeviceCommand(deviceId);
}

void JitsiConnector::selectAudioOutputDevice(const QString &deviceId)
{
    auto device = findDevice(m_audioOutputDevices, deviceId);
    if (!device) {
        qCCritical(lcJitsiConnector) << "Unkown device for id" << deviceId;
        return;
    }

    Q_EMIT executeSetAudioOutputDeviceCommand(deviceId);
}

void JitsiConnector::toggleHoldImpl()
{
    setOnHold(!m_isOnHold);
}

void JitsiConnector::setHandRaised(bool value)
{
    Q_UNUSED(value) // iframe API can only toogle
    Q_EMIT executeToggleRaiseHandCommand();
}

void JitsiConnector::onHeadsetHookSwitchChanged()
{
    const auto headsetProxy = USBDevices::instance().getHeadsetDeviceProxy();
    if (!headsetProxy->getHookSwitch()) {
        leaveConference();
    }
}

void JitsiConnector::transferAudioManagerDevicesToJitsi()
{
    auto &audioManager = AudioManager::instance();

    const auto inputDeviceId = audioManager.captureDeviceId();
    const auto outputDeviceId = audioManager.playbackDeviceId();
    const auto &devices = audioManager.devices();

    SIPAudioDevice *inputDevice = nullptr;
    SIPAudioDevice *outputDevice = nullptr;

    for (auto dev : devices) {
        if (!inputDevice && dev->isInput() && dev->uniqueId() == inputDeviceId) {
            inputDevice = dev;
        } else if (!outputDevice && dev->isOutput() && dev->uniqueId() == outputDeviceId) {
            outputDevice = dev;
        }

        if (inputDevice && outputDevice) {
            break;
        }
    }

    if (!inputDevice) {
        qCWarning(lcJitsiConnector) << "Could not find input device for id" << inputDeviceId;
    } else if (const auto jitsiInputDevice = sipToJitsiDevice(inputDevice)) {
        selectAudioInputDevice(jitsiInputDevice->deviceId());
    } else {
        qCWarning(lcJitsiConnector)
                << "Could not find jitsi input device equivalent for id" << inputDeviceId;
    }

    if (!outputDevice) {
        qCWarning(lcJitsiConnector) << "Could not find output device for id" << outputDeviceId;
    } else if (const auto jitsiOutputDevice = sipToJitsiDevice(outputDevice)) {
        selectAudioOutputDevice(jitsiOutputDevice->deviceId());
    } else {
        qCWarning(lcJitsiConnector)
                << "Could not find jitsi output device equivalent for id" << outputDeviceId;
    }
}

void JitsiConnector::updateVideoAvailability()
{
    Q_EMIT isVideoAvailableChanged();
    updateVideoCallState();
}

bool JitsiConnector::readIsLibJitsiMeetEnabled()
{
    ReadOnlyConfdSettings settings;
    return settings.value("jitsi/isLibJitsiMeetEnabled", false).toBool();
}

uint JitsiConnector::maxVideoHeight(VideoQuality quality)
{
    switch (quality) {

    case IConferenceConnector::VideoQuality::AudioOnly:
        return 0;
    case IConferenceConnector::VideoQuality::Minimum:
    case IConferenceConnector::VideoQuality::Low:
        return 180;
    case IConferenceConnector::VideoQuality::Average:
        return 360;
    case IConferenceConnector::VideoQuality::High:
        return 720;
    case IConferenceConnector::VideoQuality::Maximum:
        return 2160;
    }
    return 0;
}

bool JitsiConnector::ensureVideoBridge()
{

    // Runs until shutdown -> endpoint and token stay valid for later conferences
    if (!m_videoBridge) {
        m_videoBridge =
                new JitsiVideoBridge(m_videoModel, QUrl(GlobalInfo::instance().jitsiUrl()), this);
    }

    if (!m_videoBridge->isRunning()) {
        const auto started = m_videoBridge->start();
        if (!started) {
            qCCritical(lcJitsiConnector) << "Cannot start remote video bridge:" << started.error();
            return false;
        }
    }
    return true;
}

void JitsiConnector::setConferenceName(const QString &name)
{
    if (m_roomName != name) {
        m_roomName = name;
        Q_EMIT conferenceNameChanged();
        Q_EMIT conferenceUrlChanged();
    }
}

void JitsiConnector::setDisplayName(const QString &name)
{
    if (m_displayName != name) {
        m_displayName = name;
        Q_EMIT displayNameChanged();
    }
}

ContactInfo JitsiConnector::remoteContactInfo() const
{
    ContactInfo contactInfo;
    contactInfo.displayName = m_displayName.isEmpty() ? m_roomName : m_displayName;
    return contactInfo;
}

QUrl JitsiConnector::baseUrl() const
{
    return GlobalInfo::instance().jitsiUrl();
}

bool JitsiConnector::hasCapability(const Capability capabilityToCheck) const
{
    const static QSet<Capability> capabilties = {
        Capability::AudioMute,
        Capability::ChatInCall,
        Capability::Holdable,
        Capability::Lobby,
        Capability::MuteAll,
        Capability::NoiseSuppression,
        Capability::RaiseHand,
        Capability::RoomPassword,
        Capability::ScreenShare,
        Capability::Sharable,
        Capability::ShareUrl,
        Capability::Subtitles,
        Capability::Textpad,
        Capability::TileView,
        Capability::Transcription,
        Capability::UserKickable,
        Capability::UserRoles,
        Capability::VideoMute,
        Capability::VideoQualityAdjustable,
        Capability::VirtualBackground,
        Capability::Whiteboard,
    };

    // Only in Jitsi web ui thus hidden with native video
    const static QSet<Capability> webUiCapabilities = {
        Capability::Subtitles,     Capability::Textpad,           Capability::TileView,
        Capability::Transcription, Capability::VirtualBackground, Capability::Whiteboard,
    };

    const bool isProvidedBySessionPage =
            m_isLibJitsiMeetEnabled && capabilityToCheck == Capability::Transcription;

    if (m_isNativeVideoEnabled && !isProvidedBySessionPage
        && webUiCapabilities.contains(capabilityToCheck)) {
        return false;
    }

    return capabilties.contains(capabilityToCheck);
}

void JitsiConnector::toggleWhiteboard()
{
    Q_EMIT executeToggleWhiteboardCommand();
}

bool JitsiConnector::hasDialIn() const
{
    return m_dialInConfCodeUrl.isValid() && m_dialInNumbersUrl.isValid();
}

void JitsiConnector::requestDialInInfo()
{
    if (!hasDialIn()) {
        qCWarning(lcJitsiConnector) << "Dial in feature is not available";
        return;
    }
    if (!isInConference()) {
        qCWarning(lcJitsiConnector) << "Currently no active conference";
        return;
    }

    const QString muc = GlobalInfo::instance().jitsiMuc();

    QString roomName;
    if (muc.isEmpty()) {
        roomName = m_roomName;
    } else {
        roomName = QString("%1@%2").arg(m_roomName, muc);
    }

    QUrlQuery numbersQuery(m_dialInNumbersUrl);
    numbersQuery.addQueryItem("conference", roomName);
    QUrl numbersUrl = m_dialInNumbersUrl;
    numbersUrl.setQuery(numbersQuery);
    auto numberFuture = NetworkHelper::fetchUrlAsJson(numbersUrl);

    QUrlQuery codeQuery(m_dialInConfCodeUrl);
    codeQuery.addQueryItem("conference", roomName);
    QUrl codeUrl = m_dialInConfCodeUrl;
    codeUrl.setQuery(codeQuery);
    auto pinFuture = NetworkHelper::fetchUrlAsJson(codeUrl);

    QFuture<void> combinedFuture = QtConcurrent::run([this, numberFuture, pinFuture]() {
        const QJsonDocument numberDoc = numberFuture.result();
        const QJsonDocument pinDoc = pinFuture.result();

        // Phone numbers
        GONNECT_ASSERT(!numberDoc.isNull(), "JSON result for phone number is invalid")
        GONNECT_ASSERT(numberDoc.isObject(), "Received json must be an object")
        const auto numberObj = numberDoc.object();
        GONNECT_ASSERT(numberObj.contains("numbers"), "Number JSON must have field 'numbers'")
        const auto numbersVal = numberObj.value("numbers");
        GONNECT_ASSERT(numbersVal.isObject(), "'numbers' field must be an object")
        const auto numbersObj = numbersVal.toObject();
        GONNECT_ASSERT(!numbersObj.isEmpty(), "'numbers' field must be empty")

        QVariantMap numbersMap;
        for (auto it = numbersObj.constBegin(); it != numbersObj.constEnd(); ++it) {
            GONNECT_ASSERT(it.value().isArray(), "Numbers entry must be an array")
            numbersMap.insert(it.key(), it.value().toArray().toVariantList());
        }

        // Conference code
        GONNECT_ASSERT(!pinDoc.isNull(), "JSON result for conference code is invalid")
        GONNECT_ASSERT(pinDoc.isObject(), "Received json must be an object")
        const auto pinObj = pinDoc.object();
        GONNECT_ASSERT(pinObj.contains("id"), "JSON must contain field 'id'")
        GONNECT_ASSERT(pinObj.contains("conference"), "JSON must contain field 'conference'")

        Q_EMIT dialInfoReceived(numbersMap, QString::number(pinObj.value("id").toInteger()));
    });
}

void JitsiConnector::joinConference(const QString &conferenceId, const QString &displayName,
                                    IConferenceConnector::StartFlags startFlags)
{
    qCInfo(lcJitsiConnector).nospace().noquote() << "Entering conference " << conferenceId << " ("
                                                 << displayName << ") with flags:" << startFlags;

    auto &globalCallState = GlobalCallState::instance();

    if (!(globalCallState.globalCallState() & ICallState::State::Migrating)) {
        globalCallState.holdAllCalls(this);
    }

    if (isOnHold()) {
        toggleHold();
    }

    DateEventManager::instance().removeNotificationByRoomName(conferenceId);

    m_startWithVideo = startFlags & IConferenceConnector::StartFlag::VideoActive;

    if (m_callHistoryItem) {
        m_callHistoryItem->addFlags(CallHistoryItem::Type::JitsiMeetCall);
    } else {
        m_callHistoryItem = CallHistory::instance().addHistoryItem(
                CallHistoryItem::Type::JitsiMeetCall, "", conferenceId);
    }

    setConferenceName(conferenceId);
    setDisplayName(displayName);
    setVideoMuted(!m_startWithVideo);
    setIsInConference(true);

    GlobalMuteState::instance().setMuted(
            !(startFlags & IConferenceConnector::StartFlag::AudioActive));

    if ((startFlags & IConferenceConnector::StartFlag::ScreenShareActive)
        || (startFlags & IConferenceConnector::StartFlag::WindowShareActive)) {

        if (isInitialized()) {
            setSharingScreen(true);
        } else {
            m_isToggleScreenSharePending = true;
        }
    }

    // Create notification about ongoing conference
    if (!PlatformSession::instance().isScreenShareActive()) {
        m_inConferenceNotification = new Notification(tr("Active conference"), this->displayName(),
                                                      Notification::Priority::normal, false, this);
        m_inConferenceNotification->setDisplayHint(Notification::tray
                                                   | Notification::hideContentOnLockScreen);
        m_inConferenceNotification->setCategory("call.ongoing");
        m_inConferenceNotification->addButton(tr("Hang up"), "hangup", "call.hang-up", {});
        m_inConferenceNotification->setIcon(":/icons/gonnect.svg");

        QString ref = NotificationManager::instance().add(m_inConferenceNotification);
        connect(m_inConferenceNotification, &Notification::actionInvoked, this,
                [this, ref](QString action, QVariantList) {
                    if (action == "hangup") {
                        NotificationManager::instance().remove(ref);
                        leaveConference();
                    }
                });

        connect(m_inConferenceNotification, &QObject::destroyed, this, [this](QObject *obj) {
            if (m_inConferenceNotification == obj) {
                m_inConferenceNotification = nullptr;
            }
        });
    }

    Q_EMIT globalCallState.callStarted(true);
}

void JitsiConnector::enterPassword(const QString &password, bool rememberPassword)
{
    if (m_roomPassword != password) {
        m_roomPassword = password;
        Q_EMIT roomPasswordChanged();
    }

    setIsPasswordRequired(false);
    setIsRoomLockedInternal(true);
    Q_EMIT executePasswordCommand(password);

    if (!rememberPassword) {
        return;
    }

    QString authGroup = "jitsiRoomPasswords/" + m_roomName;

    Credentials::instance().set(
            authGroup, password,
            [this, password, authGroup](QKeychain::Error error, const QString &,
                                        const QString &message) {
                if (error == QKeychain::NoError) {
                    Q_EMIT executePasswordCommand(password);

                    if (m_roomPassword != password) {
                        m_roomPassword = password;
                        Q_EMIT roomPasswordChanged();
                    }

                    setIsPasswordRequired(false);

                    Q_EMIT executePasswordCommand(password);
                } else {
                    ErrorBus::instance().error(
                            tr("Failed to persist room password: %1").arg(message));
                }
            });
}

void JitsiConnector::resetConferenceState()
{
    if (m_callHistoryItem) {
        m_callHistoryItem->endCall();
        m_callHistoryItem.clear();
    }

    if (m_inConferenceNotification) {
        NotificationManager::instance().remove(m_inConferenceNotification->id());
        m_inConferenceNotification->deleteLater();
        m_inConferenceNotification = nullptr;
    }

    m_transcriptionMessageLookup.clear();
    m_chatRoom->clear();

    // Leave first so following toggles do not see running conference
    setIsInConference(false);

    // Reset per-conference toggle state so it doesn't leak into the next conference
    setIsSharingScreenInternal(false);
    setVideoMutedInternal(false);
    setIsLobbyEnabledInternal(false);
    setIsPasswordRequired(false);
    setIsRoomLockedInternal(false);
    setIsWaitingInLobbyInternal(false);
    setIsConnectionInterruptedInternal(false);
    if (m_isAudioMuted) {
        m_isAudioMuted = false;
        Q_EMIT isAudioMutedChanged();
    }

    setConferenceName("");
    setDisplayName("");
    Q_EMIT GlobalCallState::instance().callEnded(true);
    GlobalCallState::instance().unholdOtherCall();
}

void JitsiConnector::leaveConference()
{
    Q_EMIT executeLeaveRoomCommand();
    resetConferenceState();
}

void JitsiConnector::terminateConference()
{
    Q_EMIT executeEndConferenceCommand();
    resetConferenceState();
}

void JitsiConnector::setOnHold(bool shallHold)
{
    if (m_isOnHold != shallHold) {

        if (shallHold) {
            m_wasVideoMutedBeforeHold = isVideoMuted();

            if (!isAudioMuted()) {
                toggleMute();
            }
            if (!isVideoMuted()) {
                setVideoMuted(!isVideoMuted());
            }
        } else {
            GlobalCallState::instance().holdAllCalls(this);

            if (isAudioMuted() != GlobalMuteState::instance().isMuted()) {
                toggleMute();
            }
            if (isVideoMuted() != m_wasVideoMutedBeforeHold) {
                setVideoMuted(!isVideoMuted());
            }
        }

        m_isOnHold = shallHold;
        Q_EMIT isOnHoldChanged();
    }
}

void JitsiConnector::setAudioMuted(bool value)
{
    if (m_isAudioMuted != value) {
        m_isAudioMuted = value;
        Q_EMIT isAudioMutedChanged();
    }

    if (!m_didExecuteAudioMuteToggle) {
        GlobalMuteState::instance().setMuted(value, m_muteSync.originate());
    }

    m_didExecuteAudioMuteToggle = false;
}

bool JitsiConnector::isVideoAvailable() const
{
    return m_isVideoAvailable && VideoManager::instance().isCameraAvailable();
}

void JitsiConnector::setVideoMuted(bool shallMute)
{
    if (m_isVideoMuted != shallMute) {
        m_isVideoMuted = shallMute;
        Q_EMIT executeToggleVideoCommand();
        Q_EMIT isVideoMutedChanged();
        updateVideoCallState();
    }
}

void JitsiConnector::setTileView(bool showTileView)
{
    if (m_isTileView != showTileView) {
        setLargeVideoUser(nullptr);
        AppSettings settings;
        settings.setValue("jitsi/tileView", showTileView);
        Q_EMIT executeToggleTileViewCommand();
    }
}

void JitsiConnector::setNoiseSuppressionEnabled(bool enabled)
{
    if (m_isNoiseSupression != enabled) {
        Q_EMIT executeSetNoiseSupressionCommand(enabled);
        setIsNoiseSuppressionEnabledInternal(enabled);
    }
}

void JitsiConnector::setSubtitlesEnabled(bool enabled)
{
    if (m_isSubtitles != enabled) {
        Q_EMIT executeToggleSubtitlesCommand();
        Q_EMIT isSubtitlesEnabledChanged();
    }
}

void JitsiConnector::setSharingScreen(bool shareScreen)
{
    qCInfo(lcJitsiConnector) << "setSharingScreen" << shareScreen << "current:" << m_isSharingScreen
                             << "pending:" << m_isToggleScreenSharePending;

    if (m_isSharingScreen != shareScreen) {
        Q_EMIT executeToggleShareScreenCommand();
    }
}

ConferenceUser::Role JitsiConnector::ownRole() const
{
    return m_ownRole;
}

ConferenceUser *JitsiConnector::userById(const QString &userId) const
{
    return findUserById(userId);
}

void JitsiConnector::kickUser(const QString &id)
{
    Q_EMIT executeKickUserCommand(id);
}

void JitsiConnector::kickUser(ConferenceUser *user)
{
    if (!user) {
        qCCritical(lcJitsiConnector) << "Cannot kick nullptr user";
        return;
    }
    kickUser(user->id());
}

void JitsiConnector::lowerHand(const QString &userId)
{
    Q_EMIT executeLowerHandCommand(userId);
}

void JitsiConnector::lowerAllHands()
{
    Q_EMIT executeLowerAllHandsCommand();
}

void JitsiConnector::grantUserRole(const QString &userId, ConferenceUser::Role newRole)
{
    if (newRole != ConferenceUser::Role::Moderator) {
        qCCritical(lcJitsiConnector) << "Role" << newRole << "is not supported by Jitsi Meet";
    }
    Q_EMIT executeGrantModeratorCommand(userId);
}

void JitsiConnector::grantUserRole(ConferenceUser *user, ConferenceUser::Role newRole)
{
    if (!user) {
        qCCritical(lcJitsiConnector) << "Cannot grant role to nullptr user";
        return;
    }
    grantUserRole(user->id(), newRole);
}

void JitsiConnector::setLargeVideoUser(ConferenceUser *user)
{
    if (m_largeVideoUser != user) {
        m_largeVideoUser = user;
        Q_EMIT largeVideoUserChanged();
    }
}

QUrl JitsiConnector::conferenceUrl() const
{
    return QUrl(QString("%1/%2").arg(GlobalInfo::instance().jitsiUrl(), conferenceName()));
}

template <typename Update>
void JitsiConnector::updateUser(const QString &id, Update update)
{
    const auto it = std::ranges::find(m_users, id, &ConferenceUser::id);
    if (it == m_users.end()) {
        qCWarning(lcJitsiConnector) << "Ignoring update of unknown user" << id;
        return;
    }

    update(**it);
    Q_EMIT userChanged(std::distance(m_users.begin(), it), *it);
}

#undef GONNECT_ASSERT

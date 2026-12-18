#include "JitsiSessionProtocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::Literals::StringLiterals;

namespace {

ConferenceUser::Role roleFromString(const QString &role)
{
    if (role == "moderator"_L1) {
        return ConferenceUser::Role::Moderator;
    }
    if (role == "participant"_L1) {
        return ConferenceUser::Role::User;
    }
    return ConferenceUser::Role::None;
}

QString commandMessage(QLatin1StringView type, QJsonObject object = {})
{
    object.insert("type"_L1, type);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QList<JitsiSessionProtocol::MediaDevice> parseMediaDevices(const QJsonArray &entries)
{
    QList<JitsiSessionProtocol::MediaDevice> devices;
    for (const auto &entry : entries) {
        const auto object = entry.toObject();
        const JitsiSessionProtocol::MediaDevice device{
            .deviceId = object.value("deviceId"_L1).toString(),
            .groupId = object.value("groupId"_L1).toString(),
            .label = object.value("label"_L1).toString()
        };

        if (!device.deviceId.isEmpty()) {
            devices.append(device);
        }
    }
    return devices;
}

} // namespace

namespace JitsiSessionProtocol {
namespace {

// Reads fields of an event. On failure, it does not abort but delivers default values, remembering
// the first invalid field name in invalidField().
class EventFields
{
public:
    explicit EventFields(const QJsonObject &object) : m_object{ object } { }

    QString requiredString(QLatin1StringView key)
    {
        const auto value = m_object.value(key).toString();
        if (value.isEmpty()) {
            reject(key);
        }
        return value;
    }

    QString optionalString(QLatin1StringView key) const { return m_object.value(key).toString(); }

    bool requiredBool(QLatin1StringView key)
    {
        const auto value = m_object.value(key);
        if (!value.isBool()) {
            reject(key);
        }
        return value.toBool();
    }

    qint64 requiredInteger(QLatin1StringView key)
    {
        const auto value = m_object.value(key);
        if (!value.isDouble()) {
            reject(key);
        }
        return value.toInteger();
    }

    QJsonArray optionalArray(QLatin1StringView key) const { return m_object.value(key).toArray(); }

    /// Empty if all required fields are valid
    const QString &invalidField() const { return m_invalidField; }

private:
    void reject(QLatin1StringView key)
    {
        if (m_invalidField.isEmpty()) {
            m_invalidField = key;
        }
    }

    const QJsonObject &m_object;
    QString m_invalidField;
};

Event parseJoined(EventFields &fields)
{
    return Joined{ .participantId = fields.requiredString("participantId"_L1),
                   .role = roleFromString(fields.optionalString("role"_L1)) };
}

Event parseRoleChanged(EventFields &fields)
{
    return RoleChanged{ .participantId = fields.requiredString("participantId"_L1),
                        .role = roleFromString(fields.optionalString("role"_L1)) };
}

Event parseUserJoined(EventFields &fields)
{
    return UserJoined{ .participantId = fields.requiredString("participantId"_L1),
                       .displayName = fields.optionalString("displayName"_L1),
                       .role = roleFromString(fields.optionalString("role"_L1)),
                       .isAuthenticated = fields.requiredBool("isAuthenticated"_L1),
                       .email = fields.optionalString("email"_L1) };
}

Event parseUserLeft(EventFields &fields)
{
    return UserLeft{ .participantId = fields.requiredString("participantId"_L1) };
}

Event parseDisplayNameChanged(EventFields &fields)
{
    return DisplayNameChanged{ .participantId = fields.requiredString("participantId"_L1),
                               .displayName = fields.optionalString("displayName"_L1) };
}

Event parseParticipantMuted(EventFields &fields)
{
    return ParticipantMuted{ .participantId = fields.requiredString("participantId"_L1),
                             .isAudioMuted = fields.requiredBool("isAudioMuted"_L1),
                             .isVideoMuted = fields.requiredBool("isVideoMuted"_L1) };
}

Event parseHandRaised(EventFields &fields)
{
    const QString participantId = fields.requiredString("participantId"_L1);
    const qint64 msecs = fields.requiredInteger("timestamp"_L1);

    // Epoch itself would be a valid date time
    return HandRaised{ .participantId = participantId,
                       .dateTime =
                               msecs > 0 ? QDateTime::fromMSecsSinceEpoch(msecs) : QDateTime() };
}

Event parseDominantSpeaker(EventFields &fields)
{
    return DominantSpeaker{ .participantId = fields.requiredString("participantId"_L1) };
}

Event parseMessageReceived(EventFields &fields)
{
    return MessageReceived{ .participantId = fields.requiredString("participantId"_L1),
                            .displayName = fields.optionalString("displayName"_L1),
                            .text = fields.requiredString("text"_L1),
                            .dateTime = QDateTime::fromMSecsSinceEpoch(
                                    fields.requiredInteger("timestamp"_L1)),
                            .isFromHistory = fields.requiredBool("isFromHistory"_L1) };
}

Event parseAudioMuted(EventFields &fields)
{
    return AudioMuted{ .isMuted = fields.requiredBool("isMuted"_L1) };
}

Event parseVideoMuted(EventFields &fields)
{
    return VideoMuted{ .isMuted = fields.requiredBool("isMuted"_L1) };
}

Event parseDevices(EventFields &fields)
{
    return Devices{ .audioInputs = parseMediaDevices(fields.optionalArray("audioInputs"_L1)),
                    .audioOutputs = parseMediaDevices(fields.optionalArray("audioOutputs"_L1)) };
}

Event parsePasswordRequired(EventFields &)
{
    return PasswordRequired{};
}

Event parseRoomLockChanged(EventFields &fields)
{
    return RoomLockChanged{ .isLocked = fields.requiredBool("isLocked"_L1) };
}

Event parseLobbyWaiting(EventFields &)
{
    return LobbyWaiting{};
}

Event parseLobbyChanged(EventFields &fields)
{
    return LobbyChanged{ .isEnabled = fields.requiredBool("isEnabled"_L1) };
}

Event parseLobbyUserJoined(EventFields &fields)
{
    return LobbyUserJoined{ .participantId = fields.requiredString("participantId"_L1),
                            .displayName = fields.optionalString("displayName"_L1) };
}

Event parseLobbyUserLeft(EventFields &fields)
{
    return LobbyUserLeft{ .participantId = fields.requiredString("participantId"_L1) };
}

Event parseScreenSharing(EventFields &fields)
{
    return ScreenSharing{ .isSharing = fields.requiredBool("isSharing"_L1) };
}

Event parseMediaConnectionChanged(EventFields &fields)
{
    return MediaConnectionChanged{ .isInterrupted = fields.requiredBool("isInterrupted"_L1) };
}

Event parseNoiseSuppressionChanged(EventFields &fields)
{
    return NoiseSuppressionChanged{ .isEnabled = fields.requiredBool("isEnabled"_L1) };
}

Event parseTranscriptionChanged(EventFields &fields)
{
    return TranscriptionChanged{ .isActive = fields.requiredBool("isActive"_L1) };
}

Event parseTranscriptionReceived(EventFields &fields)
{
    return TranscriptionReceived{ .messageId = fields.requiredString("messageId"_L1),
                                  .participantId = fields.optionalString("participantId"_L1),
                                  .displayName = fields.optionalString("displayName"_L1),
                                  .language = fields.optionalString("language"_L1),
                                  .text = fields.requiredString("text"_L1),
                                  .isFinal = fields.requiredBool("isFinal"_L1) };
}

Event parseFailed(EventFields &fields)
{
    return Failed{ .reason = fields.optionalString("reason"_L1) };
}

struct EventParser
{
    QLatin1StringView type;
    Event (*parse)(EventFields &fields);
};

constexpr EventParser eventParsers[] = {
    { "audioMuted"_L1, parseAudioMuted },
    { "devices"_L1, parseDevices },
    { "displayNameChanged"_L1, parseDisplayNameChanged },
    { "dominantSpeaker"_L1, parseDominantSpeaker },
    { "failed"_L1, parseFailed },
    { "handRaised"_L1, parseHandRaised },
    { "joined"_L1, parseJoined },
    { "lobbyChanged"_L1, parseLobbyChanged },
    { "lobbyUserJoined"_L1, parseLobbyUserJoined },
    { "lobbyUserLeft"_L1, parseLobbyUserLeft },
    { "lobbyWaiting"_L1, parseLobbyWaiting },
    { "mediaConnectionChanged"_L1, parseMediaConnectionChanged },
    { "messageReceived"_L1, parseMessageReceived },
    { "noiseSuppressionChanged"_L1, parseNoiseSuppressionChanged },
    { "participantMuted"_L1, parseParticipantMuted },
    { "passwordRequired"_L1, parsePasswordRequired },
    { "roleChanged"_L1, parseRoleChanged },
    { "roomLockChanged"_L1, parseRoomLockChanged },
    { "screenSharing"_L1, parseScreenSharing },
    { "transcriptionChanged"_L1, parseTranscriptionChanged },
    { "transcriptionReceived"_L1, parseTranscriptionReceived },
    { "userJoined"_L1, parseUserJoined },
    { "userLeft"_L1, parseUserLeft },
    { "videoMuted"_L1, parseVideoMuted },
};

} // namespace

} // namespace JitsiSessionProtocol

std::expected<JitsiSessionProtocol::Event, QString>
JitsiSessionProtocol::parseEvent(const QString &message)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(message.toUtf8(), &error);
    if (!document.isObject()) {
        return std::unexpected(QStringLiteral("Invalid JSON: %1").arg(error.errorString()));
    }

    const auto object = document.object();
    const QString type = object.value("type"_L1).toString();

    for (const auto &eventParser : eventParsers) {
        if (type == eventParser.type) {
            EventFields fields(object);
            const Event event = eventParser.parse(fields);

            if (!fields.invalidField().isEmpty()) {
                return std::unexpected(
                        QStringLiteral("Event '%1' has missing or invalid field '%2'")
                                .arg(type, fields.invalidField()));
            }
            return event;
        }
    }

    return std::unexpected(QStringLiteral("Unknown event type '%1'").arg(type));
}

QString JitsiSessionProtocol::leaveCommand()
{
    return commandMessage("leave"_L1);
}

QString JitsiSessionProtocol::setAudioMutedCommand(bool isMuted)
{
    return commandMessage("setAudioMuted"_L1, { { "isMuted"_L1, isMuted } });
}

QString JitsiSessionProtocol::setVideoMutedCommand(bool isMuted)
{
    return commandMessage("setVideoMuted"_L1, { { "isMuted"_L1, isMuted } });
}

QString JitsiSessionProtocol::setAudioInputDeviceCommand(const QString &deviceId)
{
    return commandMessage("setAudioInputDevice"_L1, { { "deviceId"_L1, deviceId } });
}

QString JitsiSessionProtocol::setAudioOutputDeviceCommand(const QString &deviceId)
{
    return commandMessage("setAudioOutputDevice"_L1, { { "deviceId"_L1, deviceId } });
}

QString JitsiSessionProtocol::kickParticipantCommand(const QString &participantId)
{
    return commandMessage("kickParticipant"_L1, { { "participantId"_L1, participantId } });
}

QString JitsiSessionProtocol::grantModeratorCommand(const QString &participantId)
{
    return commandMessage("grantModerator"_L1, { { "participantId"_L1, participantId } });
}

QString JitsiSessionProtocol::muteAllCommand()
{
    return commandMessage("muteAll"_L1);
}

QString JitsiSessionProtocol::setHandRaisedCommand(bool isRaised)
{
    return commandMessage("setHandRaised"_L1, { { "isRaised"_L1, isRaised } });
}

QString JitsiSessionProtocol::lowerHandCommand(const QString &participantId)
{
    return commandMessage("lowerHand"_L1, { { "participantId"_L1, participantId } });
}

QString JitsiSessionProtocol::lowerAllHandsCommand()
{
    return commandMessage("lowerAllHands"_L1);
}

QString JitsiSessionProtocol::sendMessageCommand(const QString &text)
{

    return commandMessage("sendMessage"_L1, { { "text"_L1, text } });
}

QString JitsiSessionProtocol::joinWithPasswordCommand(const QString &password)
{
    return commandMessage("joinWithPassword"_L1, { { "password"_L1, password } });
}

QString JitsiSessionProtocol::setRoomPasswordCommand(const QString &password)
{
    return commandMessage("setRoomPassword"_L1, { { "password"_L1, password } });
}

QString JitsiSessionProtocol::setLobbyEnabledCommand(bool isEnabled)
{
    return commandMessage("setLobbyEnabled"_L1, { { "isEnabled"_L1, isEnabled } });
}

QString JitsiSessionProtocol::answerLobbyUserCommand(const QString &participantId, bool isApproved)
{

    return commandMessage(
            "answerLobbyUser"_L1,
            { { "participantId"_L1, participantId }, { "isApproved"_L1, isApproved } });
}

QString JitsiSessionProtocol::setVideoQualityCommand(uint maxHeight)
{
    return commandMessage("setVideoQuality"_L1,
                          { { "maxHeight"_L1, static_cast<qint64>(maxHeight) } });
}

QString JitsiSessionProtocol::endConferenceCommand()
{
    return commandMessage("endConference"_L1);
}

QString JitsiSessionProtocol::setOnHoldCommand(bool isOnHold)
{
    return commandMessage("setOnHold"_L1, { { "isOnHold"_L1, isOnHold } });
}

QString JitsiSessionProtocol::setScreenSharingCommand(bool isSharing)
{
    return commandMessage("setScreenSharing"_L1, { { "isSharing"_L1, isSharing } });
}

QString JitsiSessionProtocol::setNoiseSuppressionCommand(bool isEnabled)
{
    return commandMessage("setNoiseSuppression"_L1, { { "isEnabled"_L1, isEnabled } });
}

QString JitsiSessionProtocol::setTranscriptionRequestedCommand(bool isRequested)
{
    return commandMessage("setTranscriptionRequested"_L1, { { "isRequested"_L1, isRequested } });
}

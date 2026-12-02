#include "IpcChatRoom.h"
#include "ChatMessage.h"
#include "ChatUser.h"
#include "IpcDispatcher.h"
#include "ChatMessageContentText.h"
#include "ChatMessageContentVideoFile.h"
#include "ChatMessageContentImage.h"
#include "ChatMessageContentFile.h"
#include "FileContentHelper.h"
#include "AddressBook.h"
#include "ErrorBus.h"
#include "TextFormatHelper.h"

#include <algorithm>

#include <QFileInfo>
#include <QLoggingCategory>
#include <QFutureWatcher>
#include <QtConcurrent>

Q_LOGGING_CATEGORY(lcIpcChatRoom, "gonnect.app.chat.IpcChatRoom")

IpcChatRoom::IpcChatRoom(const QString &id, const QString &name, IChatProvider *chatProvider)
    : IChatRoom{ chatProvider, chatProvider },
      m_id{ id },
      m_name{ name },
      m_mainMessageContainer{ this }
{
    connect(&m_mainMessageContainer, &ChatMessageContainer::chatMessageAdded, this,
            &IpcChatRoom::chatMessageAdded);
    connect(&m_mainMessageContainer, &ChatMessageContainer::chatMessageOutOfSequenceReceived, this,
            &IpcChatRoom::chatMessageOutOfSequenceReceived);
    connect(&m_mainMessageContainer, &ChatMessageContainer::chatMessageRemoved, this,
            &IpcChatRoom::chatMessageRemoved);
    connect(&m_mainMessageContainer, &ChatMessageContainer::chatMessageMoved, this,
            &IpcChatRoom::chatMessageMoved);
    connect(&m_mainMessageContainer, &ChatMessageContainer::chatMessageContentChanged, this,
            &IpcChatRoom::chatMessageContentChanged);
    connect(&m_mainMessageContainer, &ChatMessageContainer::unreadCountChanged, this,
            [this]() { Q_EMIT notificationCountChanged(m_mainMessageContainer.unreadCount()); });

    connect(this, &IpcChatRoom::chatUsersChanged, this, &IpcChatRoom::updateIsDirectChat);
    connect(this, &IpcChatRoom::otherUserChanged, this, &IpcChatRoom::avatarPathChanged);
    connect(this, &IpcChatRoom::otherUserChanged, this, &IpcChatRoom::hasPresenceStateChanged);
    connect(this, &IpcChatRoom::otherUserChanged, this, &IpcChatRoom::presenceStateChanged);
    connect(this, &IpcChatRoom::chatUserRoomStateChanged, this,
            &IpcChatRoom::updateOwnUserJoinState);

    updateIsDirectChat();
}

void IpcChatRoom::setName(const QString &name)
{
    if (m_name != name) {
        m_name = name;
        Q_EMIT nameChanged(name);
    }
}

void IpcChatRoom::setAvatarPath(const QString &path)
{
    if (m_avatarPath != path) {
        m_avatarPath = path;
        Q_EMIT avatarPathChanged();
    }
}

void IpcChatRoom::setInvitationText(const QString &invitationText)
{
    if (m_invitationText != invitationText) {
        m_invitationText = invitationText;
        Q_EMIT invitationTextChanged();
    }
}

void IpcChatRoom::setJoinRule(JoinRule joinRule)
{
    if (m_joinRule != joinRule) {
        m_joinRule = joinRule;
        Q_EMIT joinRuleChanged();
    }
}

void IpcChatRoom::setIsDirect(bool value)
{
    if (m_isDirectChat != value) {
        m_isDirectChat = value;
        Q_EMIT isDirectChatChanged();
    }
}

void IpcChatRoom::resetUnreadCount()
{
    if (m_mainMessageContainer.unreadCount()) {
        setOwnLastReadTimestamp(QDateTime::currentDateTimeUtc());
        m_suppressOwnReadMarker = true;
        ipcDispatcher()->markAsRead(id());
        setUnreadCount(0);
    }
}

QList<ChatMessage *> IpcChatRoom::chatMessages() const
{
    return m_mainMessageContainer.chatMessages();
}

qsizetype IpcChatRoom::chatMessageCount() const
{
    return m_mainMessageContainer.count();
}

ChatMessage *IpcChatRoom::messageByIndex(qsizetype index) const
{
    return m_mainMessageContainer.at(index);
}

ChatMessage *IpcChatRoom::messageById(const QString &id) const
{
    if (id.isEmpty()) {
        return nullptr;
    }
    return m_mainMessageContainer.messageById(id);
}

void IpcChatRoom::markAsRead()
{
    if (ownLastReadTimestamp().isValid() && ownLastReadTimestamp() >= latestMessageDateTime()) {
        return;
    }

    m_suppressOwnReadMarker = false;
    setOwnLastReadTimestamp(QDateTime::currentDateTimeUtc());
    ipcDispatcher()->markAsRead(id());
}

ChatMessage *IpcChatRoom::pinnedChatMessageByIndex(qsizetype index) const
{
    if (index < 0 || index >= m_pinnedMessages.size()) {
        qCWarning(lcIpcChatRoom) << "Invalid list index:" << index;
        return nullptr;
    }
    return m_pinnedMessages.at(index);
}

ChatMessage *IpcChatRoom::chatMessageById(const QString &id) const
{
    if (id.isEmpty()) {
        return nullptr;
    }

    return m_mainMessageContainer.messageById(id);
}

qsizetype IpcChatRoom::indexOfPinnedChatMessage(ChatMessage *message) const
{
    if (!message) {
        qCWarning(lcIpcChatRoom) << "Cannot give index of nullptr";
        return -1;
    }

    return m_pinnedMessages.indexOf(message);
}

void IpcChatRoom::ensureMessageLoaded(const QString &id)
{
    if (id.isEmpty() || ChatMessage::isTemporaryEventId(id) || m_mainMessageContainer.contains(id)
        || m_loadRequestedMessageIds.contains(id)) {
        return;
    }

    if (auto *dispatcher = ipcDispatcher()) {
        m_loadRequestedMessageIds.insert(id);
        dispatcher->loadSingleMessage(m_id, id);
    }
}

ChatMessage *IpcChatRoom::latestOwnTextMessage() const
{
    using Flag = ChatMessage::Flag;

    for (qsizetype i = m_mainMessageContainer.count() - 1; i >= 0; --i) {
        auto *msg = m_mainMessageContainer.at(i);

        if ((msg->flags() & Flag::OwnMessage)
            && qobject_cast<ChatMessageContentText *>(msg->content())
            && !(msg->flags() & (Flag::Pending | Flag::Failed))) {
            return msg;
        }
    }

    return nullptr;
}

void IpcChatRoom::sendMessage(const QString &message, const QString &relatedMessageId,
                              const QString &threadId)
{
    ipcDispatcher()->sendMessage(id(), message, relatedMessageId, threadId);
}

void IpcChatRoom::sendFile(const QString &filePath, const QString &threadId)
{
    // Check file size

    auto dispatcher = ipcDispatcher();
    const auto maxSize = dispatcher->mediaSizeLimit();

    if (maxSize <= 0) {
        qCWarning(lcIpcChatRoom) << "IpcDispatcher does not allow file upload, maxSize:" << maxSize;
        return;
    }

    const QUrl url(filePath);
    const auto originalFileName = url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName()
                                                    : filePath.split(QChar('/')).last();

    const QFileInfo info(url.toLocalFile());
    if (!info.exists()) {
        qCWarning(lcIpcChatRoom) << "File" << filePath << "does not exist";
        return;
    }

    const auto fileSize = info.size();
    if (fileSize <= 0) {
        qCWarning(lcIpcChatRoom) << "File size of" << filePath << "cannot be read";
        return;
    }
    if (fileSize > maxSize) {
        qCWarning(lcIpcChatRoom) << "File size of" << filePath << "is" << fileSize
                                 << "bytes and exceeds limit of" << maxSize << "bytes";
        ErrorBus::instance().addError(
                tr("The file %1 cannot be uploaded because its size of %2 "
                   "exceeds the allowed maximum of %3.")
                        .arg(originalFileName,
                             TextFormatHelper::instance().formatFileSize(fileSize),
                             TextFormatHelper::instance().formatFileSize(maxSize)));
        return;
    }

    // Create pending/optimistic message for immediate display
    const auto tempEventId = ChatMessage::createTemporaryEventId();
    const auto ownUserId = dispatcher->ownUserId();
    QString nickName = ownUserId;
    if (const auto *ownUser = dispatcher->userById(ownUserId)) {
        nickName = ownUser->displayName();
    }

    QObject *pendingContent = nullptr;
    if (FileContentHelper::instance().fileType(filePath) == FileContentHelper::FileType::Image) {
        pendingContent = new ChatMessageContentImage(url);
    } else {
        pendingContent = new ChatMessageContentFile(filePath, originalFileName);
    }
    auto *pendingMsg = new ChatMessage(
            tempEventId, ownUserId, nickName, pendingContent, QDateTime::currentDateTimeUtc(), this,
            ChatMessage::Flag::OwnMessage | ChatMessage::Flag::Pending, threadId);
    addExistingMessage(pendingMsg, false, false);

    // "Upload" file
    auto watcher = new QFutureWatcher<QString>(this);

    connect(watcher, &QFutureWatcher<QString>::finished, watcher, &QObject::deleteLater);

    connect(watcher, &QFutureWatcher<QString>::finished, this,
            [this, watcher, filePath, originalFileName, tempEventId, threadId]() {
                const auto uploadedUrl = watcher->result();
                if (uploadedUrl.isEmpty()) {
                    qCCritical(lcIpcChatRoom) << "Error on uploading file" << filePath;
                    if (auto *msg = chatMessageById(tempEventId)) {
                        auto flags = msg->flags();
                        flags.setFlag(ChatMessage::Flag::Pending, false);
                        flags.setFlag(ChatMessage::Flag::Failed, true);
                        setMessageFlags(tempEventId, flags);
                    }
                    return;
                }

                ipcDispatcher()->sendFile(id(), uploadedUrl, originalFileName, tempEventId,
                                          threadId);
            });

    watcher->setFuture(QtConcurrent::run(
            [dispatcher, filePath]() { return dispatcher->uploadFile(filePath); }));
}

void IpcChatRoom::sendTypingPing()
{
    if (auto *dispatcher = ipcDispatcher()) {
        dispatcher->sendTypingPing(id());
    } else {
        qCCritical(lcIpcChatRoom) << "IpcChatRoom has no IpcDispatcher as parent";
    }
}

void IpcChatRoom::togglePin(const QString &messageId)
{
    if (auto *dispatcher = ipcDispatcher()) {
        const bool isCurrentlyPinned = m_pinnedMessageIds.contains(messageId);
        dispatcher->pinOrUnpinMessage(id(), messageId, !isCurrentlyPinned);
    } else {
        qCCritical(lcIpcChatRoom) << "IpcChatRoom has no IpcDispatcher as parent";
    }
}

bool IpcChatRoom::isCompletelyLoaded(const QString &threadId) const
{
    if (threadId.isEmpty()) {
        return m_isCompletelyLoaded;
    }
    return m_threadCompletelyLoaded.value(threadId, false);
}

void IpcChatRoom::setIsCompletelyLoaded(bool value, const QString &threadId)
{
    if (threadId.isEmpty()) {
        if (m_isCompletelyLoaded != value) {
            m_isCompletelyLoaded = value;
            Q_EMIT isCompletelyLoadedChanged(QString());
        }
    } else if (!m_threadCompletelyLoaded.contains(threadId)
               || m_threadCompletelyLoaded[threadId] != value) {
        m_threadCompletelyLoaded[threadId] = value;
        Q_EMIT isCompletelyLoadedChanged(threadId);
    }
}

void IpcChatRoom::addExistingMessage(ChatMessage *message, bool isUnread, bool isIndependent)
{
    Q_CHECK_PTR(message);

    if (m_mainMessageContainer.indexOf(message) >= 0) {
        return;
    }

    m_suppressOwnReadMarker = false;

    if (isUnread) {
        setUnreadCount(notificationCount() + 1);
    }

    if (auto *content = qobject_cast<ChatMessageContentVideoFile *>(message->content())) {
        // Since the thumbnail path is available later, it must produce a signal
        connect(content, &ChatMessageContentVideoFile::thumbnailFilePathChanged, this,
                [this, message]() {
                    Q_EMIT chatMessageContentChanged(indexOfMessage(message), message);
                });
    }

    const auto eventId = message->eventId();
    m_loadRequestedMessageIds.remove(eventId);

    if (!message->threadId().isEmpty()) {
        registerThreadChild(eventId, message->threadId());
    }

    m_mainMessageContainer.addMessage(message, isUnread, isIndependent);
    updatePinnedMessages();

    recalculateThreadRootFlag(eventId);
}

bool IpcChatRoom::hasMessage(const QString &messageId) const
{
    return m_mainMessageContainer.contains(messageId);
}

bool IpcChatRoom::hasMessage(const ChatMessage *message) const
{
    return m_mainMessageContainer.contains(message);
}

qsizetype IpcChatRoom::indexOfMessage(const ChatMessage *message) const
{
    return m_mainMessageContainer.indexOf(message);
}

void IpcChatRoom::removeMessage(const QString &messageId)
{
    m_pinnedMessageIds.removeOne(messageId);
    if (m_mainMessageContainer.removeMessage(messageId)) {
        const auto it =
                std::ranges::find_if(m_pinnedMessages, [messageId](const ChatMessage *message) {
                    return message->eventId() == messageId;
                });
        if (it != m_pinnedMessages.end()) {
            m_pinnedMessages.erase(it);
            Q_EMIT pinnedMessagesChanged();
        }
    }

    m_threadChildren.remove(messageId);

    QHashIterator it(m_threadChildren);
    while (it.hasNext()) {
        it.next();

        if (it.value().contains(messageId)) {
            unregisterThreadChild(messageId, it.key());
        }
    }
}

void IpcChatRoom::setPinnedMessageIds(const QStringList &messageIds)
{
    if (m_pinnedMessageIds != messageIds) {
        m_pinnedMessageIds = messageIds;
        updatePinnedMessages();
    }
}

void IpcChatRoom::updateMessageEventId(const QString &oldEventId, const QString &newEventId)
{
    if (oldEventId == newEventId) {
        return;
    }

    if (m_mainMessageContainer.contains(newEventId)) {
        // Message has already arrived while optimistic message waiting for id
        removeMessage(oldEventId);
        return;
    }

    if (auto msg = m_mainMessageContainer.updateMessageEventId(oldEventId, newEventId)) {
        msg->setEventId(newEventId);

        Q_EMIT chatMessageEventIdChanged(indexOfMessage(msg), msg);

        if (const auto it = m_threadChildren.find(oldEventId); it != m_threadChildren.end()) {
            const auto value = *it;
            m_threadChildren.erase(it);
            m_threadChildren.insert(newEventId, value);

            for (const auto &childEventId : value) {
                if (auto *childMessage = m_mainMessageContainer.messageById(childEventId)) {
                    if (childMessage->threadId() == oldEventId) {
                        childMessage->setThreadId(newEventId);
                        Q_EMIT chatMessageThreadIdChanged(indexOfMessage(childMessage),
                                                          childMessage);
                    }
                }
            }
        }

        for (auto it = m_threadChildren.begin(); it != m_threadChildren.end(); ++it) {
            if (it->remove(oldEventId)) {
                it->insert(newEventId);
            }
        }

        recalculateThreadRootFlag(newEventId);
    }
}

void IpcChatRoom::setMessageFlags(const QString &eventId, ChatMessage::Flags newFlags)
{
    if (auto msg = m_mainMessageContainer.messageById(eventId)) {
        const auto prevFlags = msg->flags();
        if (prevFlags != newFlags) {
            msg->setFlags(newFlags);
            Q_EMIT chatMessageFlagsChanged(indexOfMessage(msg), msg, prevFlags);
        }
    }
}

bool IpcChatRoom::hasPresenceState()
{
    if (!isDirectChat()) {
        return false;
    }

    if (const auto other = otherUser()) {
        return other->hasPresenceState();
    }

    return false;
}

ChatUser::PresenceState IpcChatRoom::presenceState() const
{
    if (m_isDirectChat) {
        if (const auto other = otherUser(); other && other->hasPresenceState()) {
            return other->presenceState();
        }
    }

    return ChatUser::PresenceState::Unknown;
}

IChatRoom::UserRoomState IpcChatRoom::ownUserJoinState() const
{
    return m_ownUserJoinState;
}

ChatUser *IpcChatRoom::otherUser() const
{
    return m_otherUser;
}

void IpcChatRoom::setUnreadCount(qsizetype count)
{
    m_mainMessageContainer.setUnreadCount(count);
}

void IpcChatRoom::setPermissions(Permissions permissions)
{
    if (m_permissions != permissions) {
        m_permissions = permissions;
        Q_EMIT permissionsChanged();
    }
}

void IpcChatRoom::setIsFavorite(bool value)
{
    if (m_isFavorite != value) {
        m_isFavorite = value;
        Q_EMIT isFavoriteChanged();

        if (m_isFavorite) {
            setIsLowPriority(false);
        }
    }
}

void IpcChatRoom::setIsLowPriority(bool value)
{
    if (m_isLowPriority != value) {
        m_isLowPriority = value;
        Q_EMIT isLowPriorityChanged();

        if (m_isLowPriority) {
            setIsFavorite(false);
        }
    }
}

QString IpcChatRoom::name()
{
    if (!m_name.isEmpty()) {
        return m_name;
    }
    if (const auto *other = otherUser()) {
        return other->computedName();
    }
    return QString();
}

QString IpcChatRoom::avatarPath()
{
    if (!m_avatarPath.isEmpty()) {
        return m_avatarPath;
    }
    if (const auto *other = otherUser()) {
        if (const auto *contact = AddressBook::instance().lookupByChatUser(other)) {
            return contact->avatarPath();
        }
        return other->avatarPath();
    }
    return "";
}

void IpcChatRoom::requestSetConferenceUrl(const QString &url)
{
    ipcDispatcher()->setConferenceUrl(id(), url);
}

void IpcChatRoom::loadMessages(const QString &threadId, const QString &beforeMessageId,
                               quint32 limit)
{
    if (isLoadingMessageHistory() || isCompletelyLoaded(threadId)) {
        return;
    }

    const auto anchor =
            ChatMessage::isTemporaryEventId(beforeMessageId) ? QString() : beforeMessageId;
    ipcDispatcher()->loadMessages(this, limit, threadId, anchor);

    if (!m_isInitiallyLoaded) {
        m_isInitiallyLoaded = true;
        Q_EMIT isInitiallyLoadedChanged();
    }
}

void IpcChatRoom::emitJoinedCountIfNeeded(qsizetype previousJoinedCount)
{
    if (joinedChatUserCount() != previousJoinedCount) {
        Q_EMIT joinedChatUserCountChanged();
    }
}

void IpcChatRoom::addUser(ChatUser *user, UserRoomState state)
{
    if (!user) {
        qCCritical(lcIpcChatRoom) << "The user must not be nullptr - ignoring";
        return;
    }

    if (m_chatUsers.contains(user)) {
        qCWarning(lcIpcChatRoom) << "The user is already contained in this room - ignoring";
        return;
    }

    qsizetype idx = -1;
    for (qsizetype i = 0; i < m_chatUsers.length(); ++i) {
        if (m_chatUsers.at(i)->computedName().localeAwareCompare(user->computedName()) > 0) {
            idx = i;
            break;
        }
    }

    if (idx < 0) {
        idx = std::max(static_cast<qsizetype>(0), m_chatUsers.length());
    }

    const auto previousJoinedCount = joinedChatUserCount();

    connect(user, &ChatUser::destroyed, this, [this](QObject *obj) {
        if (auto user = qobject_cast<ChatUser *>(obj)) {
            removeUser(user);
        }
    });

    connect(user, &ChatUser::avatarPathChanged, this, [this]() {
        if (m_isDirectChat) {
            Q_EMIT avatarPathChanged();
        }
    });

    m_chatUsers.insert(idx, user);
    m_chatUserLookup.insert(user->id(), user);
    m_userRoomStates.insert(user, state);

    Q_EMIT chatUserAdded(idx, user, state);
    Q_EMIT chatUsersChanged();
    Q_EMIT chatUserRoomStateChanged(idx, user, state);

    emitJoinedCountIfNeeded(previousJoinedCount);

    updateOtherUser();
}

void IpcChatRoom::removeUser(ChatUser *user)
{
    if (!user) {
        qCCritical(lcIpcChatRoom) << "The user must not be nullptr - ignoring";
        return;
    }

    const auto idx = m_chatUsers.indexOf(user);

    if (idx >= 0) {
        const auto previousJoinedCount = joinedChatUserCount();
        m_chatUsers.removeAt(idx);
        m_chatUserLookup.remove(user->id());
        m_userRoomStates.remove(user);
        m_readMarkers.remove(user->id());

        user->disconnect(this);

        Q_EMIT chatUserRemoved(idx, user);
        Q_EMIT chatUsersChanged();
        emitJoinedCountIfNeeded(previousJoinedCount);
        updateOtherUser();
    } else {
        qCCritical(lcIpcChatRoom) << "The user" << *user << "is supposed to be removed from room"
                                  << id() << "but could not be found amongst its members.";
    }
}

void IpcChatRoom::setUserRoomState(ChatUser *user, UserRoomState state)
{
    if (!user) {
        qCCritical(lcIpcChatRoom) << "The user must not be nullptr - ignoring";
        return;
    }

    if (!m_chatUsers.contains(user)) {
        qCCritical(lcIpcChatRoom) << "The user" << *user << "is supposed to be updated in room"
                                  << id() << "but could not be found amongst its members.";
        return;
    }

    const auto previousJoinedCount = joinedChatUserCount();
    m_userRoomStates.insert(user, state);
    Q_EMIT chatUserRoomStateChanged(m_chatUsers.indexOf(user), user, state);

    emitJoinedCountIfNeeded(previousJoinedCount);
}

void IpcChatRoom::setUserRoomState(qsizetype index, UserRoomState state)
{
    if (index >= m_chatUsers.length()) {
        qCCritical(lcIpcChatRoom)
                << QString("The index %1 is out of bounds (number of users is %2)")
                           .arg(index)
                           .arg(m_chatUsers.length());
        return;
    }

    auto user = q_check_ptr(m_chatUsers.at(index));

    const auto previousJoinedCount = joinedChatUserCount();
    m_userRoomStates.insert(user, state);
    Q_EMIT chatUserRoomStateChanged(index, user, state);

    emitJoinedCountIfNeeded(previousJoinedCount);
}

ChatUser *IpcChatRoom::chatUserById(const QString &userId) const
{
    return m_chatUserLookup.value(userId, nullptr);
}

void IpcChatRoom::setTypingUsers(const QList<ChatUser *> &users)
{
    m_typingUsers = users;

    std::sort(m_typingUsers.begin(), m_typingUsers.end(),
              [](const ChatUser *left, const ChatUser *right) -> bool {
                  return left->computedName().localeAwareCompare(right->computedName()) < 0;
              });

    Q_EMIT typingUsersChanged();
}

qsizetype IpcChatRoom::joinedChatUserCount() const
{
    qsizetype count = 0;
    for (auto *user : m_chatUsers) {
        if (m_userRoomStates.value(user) == UserRoomState::Joined) {
            ++count;
        }
    }
    return count;
}

IChatRoom::UserRoomState IpcChatRoom::chatUserRoomState(ChatUser *user) const
{
    if (!user) {
        qCCritical(lcIpcChatRoom) << "The user must not be nullptr - ignoring";
        return UserRoomState::Unjoined;
    }

    if (!m_userRoomStates.contains(user)) {
        return UserRoomState::Unjoined;
    }

    return m_userRoomStates.value(user);
}

bool IpcChatRoom::isUserMemberOfRoom(const QString &userId) const
{
    const auto user = m_chatUserLookup.value(userId, nullptr);
    static const QSet<UserRoomState> okStates = { UserRoomState::Joined, UserRoomState::Invited,
                                                  UserRoomState::Knocked };
    return user && okStates.contains(m_userRoomStates.value(user));
}

bool IpcChatRoom::isUserInvitable(ChatUser *user) const
{
    if (!user) {
        return false;
    }

    static const QSet<UserRoomState> allowedStates = { UserRoomState::Unjoined,
                                                       UserRoomState::Banned };

    return allowedStates.contains(chatUserRoomState(user));
}

const QList<ChatUser *> &IpcChatRoom::chatUsers() const
{
    return m_chatUsers;
}

const QList<ChatUser *> &IpcChatRoom::typingUsers() const
{
    return m_typingUsers;
}

void IpcChatRoom::setReadTimestamp(const QHash<QString, QDateTime> &reads)
{
    bool hasChanged = false;

    for (const auto &[userId, newTime] : reads.asKeyValueRange()) {
        const auto oldTime = m_readMarkers.value(userId);
        if (!oldTime.isValid() || oldTime < newTime) {
            m_readMarkers.insert(userId, newTime);
            hasChanged = true;
        }
    }

    if (hasChanged) {
        Q_EMIT readMarkersChanged();
    }
}

QDateTime IpcChatRoom::lastReadTimestamp(const QString &userId) const
{
    return m_readMarkers.value(userId);
}

QDateTime IpcChatRoom::ownLastReadTimestamp() const
{
    return m_ownLastReadTimestamp;
}

void IpcChatRoom::setOwnLastReadTimestamp(const QDateTime &timestamp)
{
    if (m_suppressOwnReadMarker) {
        return;
    }
    if (m_ownLastReadTimestamp != timestamp) {
        m_ownLastReadTimestamp = timestamp;
        Q_EMIT ownLastReadTimestampChanged();
    }
}

void IpcChatRoom::clear()
{
    m_threadChildren.clear();
    m_pinnedMessageIds.clear();
    m_loadRequestedMessageIds.clear();
    m_readMarkers.clear();

    if (!m_pinnedMessages.isEmpty()) {
        m_pinnedMessages.clear();
        Q_EMIT pinnedMessagesChanged();
    }

    m_threadCompletelyLoaded.clear();

    m_mainMessageContainer.clear();

    Q_EMIT chatMessagesReset();
}

void IpcChatRoom::updateIsDirectChat()
{
    setIsDirect(m_chatUsers.size() <= 2);
}

void IpcChatRoom::updateOtherUser()
{
    // Find other
    ChatUser *other = nullptr;
    if (m_chatUsers.size() == 2) {
        const auto chatProvider = q_check_ptr(qobject_cast<const IpcDispatcher *>(parent()));

        if (m_chatUsers.at(0)->id() == chatProvider->ownUserId()) {
            other = m_chatUsers.at(1);
        } else {
            other = m_chatUsers.at(0);
        }
    }

    // Update
    if (m_otherUser != other) {

        if (m_otherUserContext) {
            m_otherUserContext->deleteLater();
            m_otherUserContext = nullptr;
        }

        m_otherUser = other;

        if (other) {
            m_otherUserContext = new QObject(this);

            connect(other, &QObject::destroyed, m_otherUserContext, [this](QObject *) {
                m_otherUserContext->deleteLater();
                m_otherUserContext = nullptr;
                m_otherUser = nullptr;

                Q_EMIT otherUserChanged();
            });

            connect(other, &ChatUser::displayNameChanged, m_otherUserContext,
                    [this]() { Q_EMIT nameChanged(name()); });

            connect(other, &ChatUser::hasPresenceStateChanged, m_otherUserContext,
                    [this]() { Q_EMIT hasPresenceStateChanged(); });

            connect(other, &ChatUser::presenceStateChanged, m_otherUserContext,
                    [this]() { Q_EMIT presenceStateChanged(); });

            connect(other, &ChatUser::avatarPathChanged, m_otherUserContext,
                    [this]() { Q_EMIT avatarPathChanged(); });

            connect(&AddressBook::instance(), &AddressBook::chatUserMappingAdded,
                    m_otherUserContext, [this](ChatUser *chatUser) {
                        if (chatUser == m_otherUser) {
                            Q_EMIT avatarPathChanged();
                        }
                    });

            connect(&AddressBook::instance(), &AddressBook::chatUserAvatarChanged,
                    m_otherUserContext, [this](ChatUser *chatUser) {
                        if (chatUser == m_otherUser) {
                            Q_EMIT avatarPathChanged();
                        }
                    });
        }

        Q_EMIT otherUserChanged();
        Q_EMIT nameChanged(name());
    }
}

void IpcChatRoom::updateOwnUserJoinState(qsizetype, ChatUser *user, UserRoomState state)
{
    const auto ownUserId = ipcDispatcher()->ownUserId();
    if (user->id() == ownUserId) {
        m_ownUserJoinState = state;
        Q_EMIT ownUserJoinStateChanged();
    }
}

IpcDispatcher *IpcChatRoom::ipcDispatcher() const
{
    return q_check_ptr(qobject_cast<IpcDispatcher *>(parent()));
}

void IpcChatRoom::updatePinnedMessages()
{
    QList<ChatMessage *> messages;
    messages.reserve(m_pinnedMessageIds.size());

    for (const auto &id : std::as_const(m_pinnedMessageIds)) {
        if (auto *chatMessage = chatMessageById(id)) {
            messages.append(chatMessage);
        } else {
            ensureMessageLoaded(id);
        }
    }

    std::ranges::sort(messages, [](const ChatMessage *a, const ChatMessage *b) -> bool {
        return a->timestamp() < b->timestamp();
    });

    if (m_pinnedMessages != messages) {
        m_pinnedMessages = messages;
        Q_EMIT pinnedMessagesChanged();
    }
}

void IpcChatRoom::registerThreadChild(const QString &childEventId, const QString &threadId)
{
    if (childEventId.isEmpty() || threadId.isEmpty()) {
        return;
    }

    m_threadChildren[threadId].insert(childEventId);
    recalculateThreadRootFlag(threadId);
}

void IpcChatRoom::unregisterThreadChild(const QString &childEventId, const QString &threadId)
{
    if (childEventId.isEmpty() || threadId.isEmpty()) {
        return;
    }

    auto it = m_threadChildren.find(threadId);
    if (it != m_threadChildren.end()) {
        it->remove(childEventId);
        if (it->isEmpty()) {
            m_threadChildren.erase(it);
        }
    }

    recalculateThreadRootFlag(threadId);
}

void IpcChatRoom::recalculateThreadRootFlag(const QString &eventId)
{
    auto *message = m_mainMessageContainer.messageById(eventId);
    if (!message) {
        return;
    }

    using Flag = ChatMessage::Flag;

    const bool shouldBeRoot = m_threadChildren.contains(eventId);
    const bool isRoot = message->flags() & Flag::ThreadRoot;

    if (shouldBeRoot == isRoot) {
        return;
    }

    const auto prevFlags = message->flags();
    auto newFlags = message->flags();
    newFlags.setFlag(Flag::ThreadRoot, shouldBeRoot);
    message->setFlags(newFlags);

    Q_EMIT chatMessageFlagsChanged(indexOfMessage(message), message, prevFlags);
}

void IpcChatRoom::resortMessage(ChatMessage *message)
{
    if (indexOfMessage(message) < 0) {
        return;
    }

    m_mainMessageContainer.resortMessage(message);
    updatePinnedMessages();
}

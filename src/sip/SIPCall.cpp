#include <QLoggingCategory>
#include <QRegularExpression>
#include <QUrl>
#include <qurlquery.h>
#include <QStringBuilder>

#include "SIPCall.h"
#include "SIPCallManager.h"
#include "SIPAccount.h"
#include "SIPRemotePartyId.h"
#include "AudioManager.h"
#include "AudioPort.h"
#include "ResponseLoader.h"
#include "RingToneFactory.h"
#include "RingTone.h"
#include "EnumTranslation.h"
#include "CallHistory.h"
#include "CallHistoryItem.h"
#include "NumberStats.h"
#include "IMHandler.h"
#include "media/Sniffer.h"
#include "ViewHelper.h"
#include "Notification.h"
#include "NotificationManager.h"
#include "GlobalCallState.h"
#include "ErrorBus.h"

#include <pjsua-lib/pjsua.h>
#include <pjsua-lib/pjsua_internal.h>

Q_LOGGING_CATEGORY(lcSIPCall, "gonnect.sip.call")

using namespace std::chrono_literals;

const QChar UnicodeBel(0x0007);
const QChar UnicodeBackspace(0x0008);

SIPCall::SIPCall(SIPAccount *account, int callId, const QString &contactId, bool silent)
    : ICallState(account),
      pj::Call(*account, callId),
      m_account(account),
      m_isSilent(silent),
      m_contactId(contactId)
{
    auto &sipCallManager = SIPCallManager::instance();
    sipCallManager.addCall(this);

    m_imHandler = new IMHandler(this);
    connect(m_imHandler, &IMHandler::capabilitiesChanged, this, &SIPCall::capabilitiesChanged);
    connect(m_imHandler, &IMHandler::meetingRequested, [](const QString &accountId, int callId) {
        SIPCallManager::instance().triggerCapability(accountId, callId, "jitsi:openMeeting");
    });

    // Initialize basic call info
    // This can only be done here for incoming calls, because an outgoing call has its infos not set
    // yet. But incoming calls must be treated here to check whether the contact/number is blocked
    if (callId >= 0) {
        try {
            const pj::CallInfo ci = getInfo();
            const auto remoteUri = QString::fromStdString(ci.remoteUri);

            if (!m_isSilent && !m_historyItem) {
                setContactInfo(remoteUri, ci.role != PJSIP_ROLE_UAC);
                updateIsBlocked();
            }
        } catch (const pj::Error &err) {
            qCWarning(lcSIPCall) << "failed to get call info in constructor: " << err.info();
        }
    }

    connect(this, &SIPCall::isBlockedChanged, this,
            [this]() { Q_EMIT SIPCallManager::instance().isBlockedChanged(this); });
    connect(&sipCallManager, &SIPCallManager::blocksChanged, this, &SIPCall::updateIsBlocked);

    // Forward muted state to ICallState
    connect(&AudioManager::instance(), &AudioManager::isAudioCaptureMutedChanged, this,
            &SIPCall::updateMutedState);
    updateMutedState();

    if (!silent && callId < 0) {
        auto &globalCallState = GlobalCallState::instance();
        Q_EMIT globalCallState.callStarted(false);
        globalCallState.holdAllCalls(this);
    }

    // Call delay
    m_callDelayCycleTimer.setInterval(10s);
    connect(&m_callDelayCycleTimer, &QTimer::timeout, this, [this]() {
        QString digit = QString("%1").arg((m_callDelayCounter % 9) + 1);
        m_callDelayCounter++;

        requestCallDelay(digit);
    });

    connect(this, &SIPCall::capabilitiesChanged, [this]() {
        if (m_imHandler->dtmfDebugEnabled() && isEstablished()
            && !m_callDelayCycleTimer.isActive()) {
            m_callDelayCycleTimer.start();
        }
    });

    AudioManager::instance().acquireDevice();

    // Setup rtt timeout
    m_rttTimeoutTimer.setSingleShot(true);
    m_rttTimeoutTimer.setInterval(6s);
    connect(&m_rttTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_currentRttBubble.isEmpty()) {
            Q_EMIT rttBubbleCommitted(m_currentRttBubble);
            m_currentRttBubble = "";
        }
    });

    // Setup stats updater
    m_statsTimer.setInterval(5s);
    connect(&m_statsTimer, &QTimer::timeout, this, &SIPCall::updateRtcpStats);
}

SIPCall::~SIPCall()
{
    AudioManager::instance().releaseDevice();

    if (m_isEmergencyCall) {
        Q_EMIT ViewHelper::instance().hideEmergency();
    }

    auto &ringToneFactory = RingToneFactory::instance();
    if (m_incoming) {
        ringToneFactory.zipTone()->stop();

        if (m_callInfoUiState == SIPCallInfo::UiState::Ringout) {
            ringToneFactory.ringingTone()->stop();
        }
    } else {
        ringToneFactory.ringingTone()->stop();
    }

    endHistoryItem();

    qDeleteAll(m_metadata);
    m_metadata.clear();

    SIPCallManager::instance().removeCall(this);
    Q_EMIT GlobalCallState::instance().callEnded(false);

    // Prevent unhold in the same event loop tick to prevent confused pjsip segfault
    QTimer::singleShot(0, &GlobalCallState::instance(),
                       []() { GlobalCallState::instance().unholdOtherCall(); });
}

void SIPCall::parseCallRouting(pjsip_msg *msg)
{
    static const pj_str_t historyInfoName = { const_cast<char *>("History-Info"), 12 };
    static const pj_str_t diversionName = { const_cast<char *>("Diversion"), 9 };

    QStringList historyInfoHeaders;
    QStringList diversionHeaders;

    if (msg) {
        for (const pjsip_hdr *hdr = msg->hdr.next; hdr != &msg->hdr; hdr = hdr->next) {
            const bool isHistoryInfo = pj_stricmp(&hdr->name, &historyInfoName) == 0;
            const bool isDiversion = !isHistoryInfo && pj_stricmp(&hdr->name, &diversionName) == 0;
            if (!isHistoryInfo && !isDiversion) {
                continue;
            }

            const auto *gs = reinterpret_cast<const pjsip_generic_string_hdr *>(hdr);
            const auto value = QString::fromUtf8(gs->hvalue.ptr, static_cast<int>(gs->hvalue.slen));

            (isHistoryInfo ? historyInfoHeaders : diversionHeaders).append(value);
        }
    }

    m_callRoutingHops = SIPCallRoutingHop::parse(historyInfoHeaders, diversionHeaders);

    if (m_historyItem) {
        m_historyItem->setHops(routingHopNumbers());
    }
}

void SIPCall::call(const QString &dst_uri, const pj::CallOpParam &prm)
{
    if (m_account && m_account->isRTTEnabled()) {
        makeCall(dst_uri.toStdString(), prm);
    } else {
        pj::CallOpParam tmpPrm = prm;
        tmpPrm.opt.textCount = 0;

        makeCall(dst_uri.toStdString(), tmpPrm);
    }
}

void SIPCall::onCallState(pj::OnCallStateParam &prm)
{
    Q_UNUSED(prm)

    if (!m_managerNotified) {
        SIPCallManager::instance().updateCallCount();
        m_managerNotified = true;
    }

    pj::CallInfo ci;
    try {
        ci = getInfo();
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "onCallState: call info unavailable, treating as disconnected:"
                             << QString::fromStdString(err.info(false));
        m_statsTimer.stop();
        m_isDisconnected = true;
        m_account->removeCall(this);
        m_isEstablished = false;
        m_earlyCallState = false;
        return;
    }
    const auto remoteUri = QString::fromStdString(ci.remoteUri);

    if (!m_isSilent && !m_historyItem) {
        setContactInfo(remoteUri, ci.role != PJSIP_ROLE_UAC);
        updateIsBlocked();
    }

    auto &ringToneFactory = RingToneFactory::instance();

    const auto statusCode = ci.lastStatusCode;
    qCInfo(lcSIPCall).nospace() << "Call State: " << ci.stateText << " (" << remoteUri << ")"
                                << " last status code: "
                                << EnumTranslation::instance().sipStatusCode(statusCode) << " ("
                                << statusCode << ") " << " last reason " << ci.lastReason
                                << " contactId " << m_contactId;

    if (statusCode == PJSIP_SC_RINGING) {
        if (!m_isSilent && !m_incoming) {
            ringToneFactory.ringingTone()->start();
            removeCallState(ICallState::State::InProgress);
            addCallState(ICallState::State::RingingOutgoing);
            m_isInProgress = false;
        }
    }

    switch (ci.state) {
    case PJSIP_INV_STATE_NULL:
        if (!m_isSilent) {
            setCallState(ICallState::State::Idle);
            ringToneFactory.ringingTone()->stop();
            ringToneFactory.zipTone()->stop();
        }
        break;

    case PJSIP_INV_STATE_CONNECTING:
    case PJSIP_INV_STATE_CALLING:
        if (!m_isSilent && !m_incoming) {
            m_isInProgress = true;
            addCallState(ICallState::State::InProgress);
        }
        break;

    case PJSIP_INV_STATE_INCOMING:
        break;

    case PJSIP_INV_STATE_EARLY:
        if (m_incoming) {
            if (!priorityOverride()
                && (GlobalCallState::instance().globalCallState()
                    & ICallState::State::CallActive)) {
                addCallState(ICallState::State::KnockingIncoming);
                ringToneFactory.zipTone()->start();
            } else {
                addCallState(ICallState::State::RingingIncoming);
            }
        }
        if (!m_isSilent && !m_incoming) {
            m_wasEstablished = true;
            m_earlyCallState = true;
            Q_EMIT earlyCallStateChanged();
        }
        break;

    case PJSIP_INV_STATE_CONFIRMED:
        setCallInfoUiState(SIPCallInfo::UiState::None);

        if (!m_isSilent) {
            removeCallState(ICallState::State::RingingIncoming
                            | ICallState::State::KnockingIncoming);
            removeCallState(ICallState::State::RingingOutgoing);
            removeCallState(ICallState::State::InProgress);
            addCallState(ICallState::State::CallActive | ICallState::State::AudioActive);

            m_isEstablished = true;
            m_wasEstablished = true;
            m_establishedTime = QDateTime::currentDateTime();

            if (m_historyItem) {
                m_historyItem->addFlags(CallHistoryItem::Type::Established);
            }

            if (isEmergencyCall()) {
                Q_EMIT ViewHelper::instance().hideEmergency();
            }
            Q_EMIT establishedChanged();

            m_earlyCallState = false;
            Q_EMIT earlyCallStateChanged();

            if (m_account && m_account->isInstantMessagingAllowed()) {
                if (!m_imHandler->capabilitiesSent()) {
                    QTimer::singleShot(2s, this, [this]() { m_imHandler->sendCapabilities(); });
                }
            }

            createOngoingCallNotification();

            // Propagate already existing hold state that was set during ringing phase.
            // For some reason, a direct hold() produces a pjsip error, hence the timer.
            QTimer::singleShot(1ms, this, [this]() {
                if (isHolding()) {
                    hold();
                }
            });

            m_statsTimer.start();
            updateRtcpStats();
        }

        // Send DTMF post tasks if present
        if (!m_postTask.isEmpty()) {
            auto &cm = SIPCallManager::instance();
            QString task = m_postTask;
            cm.sendDtmf(m_account->id(), getId(), task);
            m_postTask = "";
        }

        break;

    case PJSIP_INV_STATE_DISCONNECTED:
        m_statsTimer.stop();
        m_isDisconnected = true;

        if (!m_isEstablished && m_incoming) {
            Q_EMIT missed();
        }

        qCInfo(lcSIPCall).nospace() << "Call state disconnected, reason: " << ci.lastReason << ", "
                                    << EnumTranslation::instance().sipStatusCode(statusCode) << " ("
                                    << statusCode << ")";

        setCallInfoUiState(SIPCallInfo::UiState::None);

        ringToneFactory.zipTone()->stop();
        ringToneFactory.ringingTone()->stop();

        if (!m_isSilent
            && !(GlobalCallState::instance().globalCallState() & ICallState::State::Migrating)) {
            setCallState(ICallState::State::Idle | (callState() & ICallState::State::Migrating));

            if (m_inTransfer) {
                // Don't play any tones when in transfer
            } else if (m_isEstablished) {
                ringToneFactory.endTone()->start();
            } else if (!m_incoming) {
                if (statusCode == PJSIP_SC_BUSY_HERE) {
                    ringToneFactory.busyTone()->start(5);
                } else if (static_cast<int>(statusCode) >= 400
                           && static_cast<int>(statusCode) < 700) {
                    ringToneFactory.congestionTone()->start(5);
                }
            }
        }

        if (isEmergencyCall()) {
            Q_EMIT ViewHelper::instance().hideEmergency();
        }

        m_account->removeCall(this);
        m_isEstablished = false;
        m_earlyCallState = false;

        if (m_imHandler->dtmfDebugEnabled() && m_callDelayCycleTimer.isActive()) {
            m_callDelayCycleTimer.stop();
        }

        break;

    default:
        break;
    }

    qCInfo(lcSIPCall) << "Emitting call state of call" << getId() << "and status" << statusCode;
    Q_EMIT SIPCallManager::instance().callState(getId(), statusCode);
}

void SIPCall::onCallMediaState(pj::OnCallMediaStateParam &prm)
{
    Q_UNUSED(prm);

    auto &audManager = AudioManager::instance();

    pj::CallInfo ci;
    try {
        ci = getInfo();
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "onCallMediaState: call info unavailable, session terminated:"
                             << QString::fromStdString(err.info(false));
        return;
    }
    pj::AudioMedia aud_med;

    pj::AudioMedia &speaker_media = audManager.getPlaybackDevMedia();
    pj::AudioMedia &mic_media = audManager.getCaptureDevMedia();

    for (unsigned i = 0; i < ci.media.size(); ++i) {

        const auto &mediaInfo = ci.media[i];

        if (mediaInfo.type == PJMEDIA_TYPE_TEXT && mediaInfo.status == PJSUA_CALL_MEDIA_ACTIVE) {

            m_hasRtt = true;
            Q_EMIT hasRttChanged();

            continue;
        }

        if (mediaInfo.type == PJMEDIA_TYPE_AUDIO) {

            switch (mediaInfo.status) {

            case PJSUA_CALL_MEDIA_NONE:
                break;

            case PJSUA_CALL_MEDIA_LOCAL_HOLD:
                break;

            case PJSUA_CALL_MEDIA_ACTIVE:
            case PJSUA_CALL_MEDIA_REMOTE_HOLD: {
                if (!m_isSilent) {
                    addCallState(ICallState::State::CallActive | ICallState::State::AudioActive);
                    removeCallState(ICallState::State::RingingIncoming
                                    | ICallState::State::KnockingIncoming);
                    if (m_callInfoUiState == SIPCallInfo::UiState::None) {
                        RingToneFactory::instance().ringingTone()->stop();
                    }
                    RingToneFactory::instance().zipTone()->stop();

                    qCInfo(lcSIPCall) << "Found media, index" << i << "of" << ci.media.size();
                    try {
                        aud_med = getAudioMedia(i);
                    } catch (const pj::Error &err) {
                        qCCritical(lcSIPCall) << "failed to get audio media: " << err.info();
                        continue;
                    }

                    try {
                        mic_media.startTransmit(aud_med);
                    } catch (pj::Error &err) {
                        qCCritical(lcSIPCall)
                                << "failed to start mic media transmission: " << err.info();
                        ErrorBus::instance().addFatalError(
                                tr("Failed to initialize microphone audio"));
                    }

                    if (auto *port = dynamic_cast<AudioPort *>(&speaker_media)) {
                        port->padSilence();
                    }

                    try {
                        aud_med.startTransmit(speaker_media);
                    } catch (pj::Error &err) {
                        qCCritical(lcSIPCall)
                                << "failed to start aud media transmission: " << err.info();
                        ErrorBus::instance().addFatalError(tr("Failed to initialize call audio"));
                    }

                    if (!m_sniffer) {
                        m_sniffer = new Sniffer(this);
                        m_sniffer->initialize();

                        try {
                            aud_med.startTransmit(dynamic_cast<pj::AudioMediaPort &>(*m_sniffer));
                        } catch (pj::Error &err) {
                            qCCritical(lcSIPCall)
                                    << "failed to start audio level transmission: " << err.info();
                        }

                        connect(m_sniffer, &Sniffer::audioLevelChanged, this, [this]() {
                            Q_EMIT SIPCallManager::instance().audioLevelChanged(
                                    this, m_sniffer->audioLevel());
                        });
                    }

                    if (SIPCallManager::instance().isConferenceMode()) {
                        SIPCallManager::instance().updateConferenceBridge();
                    }
                }

                break;
            }
            case PJSUA_CALL_MEDIA_ERROR:
                break;
            }
        }
    }
}

void SIPCall::onInstantMessage(pj::OnInstantMessageParam &prm)
{
    m_imHandler->process(QString::fromStdString(prm.contentType),
                         QString::fromStdString(prm.msgBody));
}

void SIPCall::onCallRxText(pj::OnCallRxTextParam &prm)
{
    QString oldRttBubble = m_currentRttBubble;

    if (!prm.text.empty()) {
        auto text = QString::fromStdString(prm.text);

        for (const auto &ch : std::as_const(text)) {

            // Handle backspace
            if (ch == UnicodeBackspace) {
                if (!m_currentRttBubble.isEmpty()) {
                    m_currentRttBubble.removeLast();
                }
            }

            // Handle BEL
            else if (ch == UnicodeBel) {
                Q_EMIT rttAttention();
            }

            // Handle line feed
            else if (!m_currentRttBubble.isEmpty()
                     && (ch == QChar::CarriageReturn || ch == QChar::LineFeed
                         || ch == QChar::LineSeparator)) {
                Q_EMIT rttBubbleCommitted(m_currentRttBubble);
                m_currentRttBubble = "";
            }

            // Best of the rest
            else {
                m_currentRttBubble += ch;
            }
        }

        m_rttTimeoutTimer.start();
    }

    // Detect if we're missing a sequence
    if (m_lastRttSequence >= 0 && prm.seq > m_lastRttSequence + 1) {
        quint16 lostSequences = prm.seq - m_lastRttSequence - 1;
        m_currentRttBubble += QString("�").repeated(lostSequences);
    }
    m_lastRttSequence = prm.seq;

    if (oldRttBubble != m_currentRttBubble) {
        Q_EMIT rttBubbleChanged(m_currentRttBubble);
    }
}

void SIPCall::rttSend(const QString &text)
{
    pj::CallSendTextParam prm;
    prm.text = text.toStdString();
    sendText(prm);
}

void SIPCall::rttSendLineSeperator()
{
    rttSend(QString(QChar::LineFeed));
}

void SIPCall::rttSendCRLF()
{
    rttSend(QChar::CarriageReturn % QChar::LineFeed);
}

void SIPCall::rttSendBackspace()
{
    rttSend(UnicodeBackspace);
}

void SIPCall::rttSendBell()
{
    rttSend(UnicodeBel);
}

void SIPCall::onInstantMessageStatus(pj::OnInstantMessageStatusParam &prm)
{
    if (prm.code >= 200 && prm.code < 300) {
        return;
    }

    qCWarning(lcSIPCall) << "failed to send message:" << prm.code << prm.reason;
}

void SIPCall::onDtmfDigit(pj::OnDtmfDigitParam &prm)
{
    // INFO: Currently only used for DTMF call latency debugging
    setCallDelayRx(QDateTime::currentMSecsSinceEpoch(), QString::fromStdString(prm.digit));
}

void SIPCall::onCallTsxState(pj::OnCallTsxStateParam &prm)
{
    if (prm.e.body.tsxState.type == PJSIP_EVENT_RX_MSG) {
        const auto *rxData =
                static_cast<const pjsip_rx_data *>(prm.e.body.tsxState.src.rdata.pjRxData);
        const pjsip_msg *msg = rxData ? rxData->msg_info.msg : nullptr;
        parseCallInfo(msg);
        parseRemotePartyId(msg);
        bindDialogTransport(rxData);
    }

    const auto header = QString::fromStdString(prm.e.body.tsxState.src.rdata.wholeMsg);

    if (header.startsWith("UPDATE")) {
        static const QRegularExpression regex("P-Asserted-Identity: (?<identity>.*?)(\\r\\n?|\\n)");

        const auto matchResult = regex.match(header);
        if (matchResult.hasMatch()) {
            const QString newIdentity = matchResult.captured("identity");
            pj::CallInfo ci;
            try {
                ci = getInfo();
            } catch (const pj::Error &err) {
                qCWarning(lcSIPCall) << "failed to get call info in onCallTsxState: " << err.info();
                return;
            }

            setContactInfo(newIdentity, ci.role != PJSIP_ROLE_UAC);
            qCDebug(lcSIPCall) << "New call user identity found:" << newIdentity;
        }
    }
}

pj::AudioMedia *SIPCall::audioMedia() const
{
    const auto callInfo = getInfo();

    for (unsigned i = 0; i < callInfo.media.size(); ++i) {
        if (callInfo.media[i].type == PJMEDIA_TYPE_AUDIO) {
            return static_cast<pj::AudioMedia *>(getMedia(i));
        }
    }
    return nullptr;
}

bool SIPCall::hold()
{
    pj::CallOpParam op(true);
    addCiscoRemoteCcHeader(op, "hold");

    try {
        setHold(op);
    } catch (pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to hold call:" << err.info();
        return false;
    }

    setIsHolding(true);

    return true;
}

bool SIPCall::unhold()
{
    pj::CallOpParam op(true);
    addCiscoRemoteCcHeader(op, "resume");
    op.opt.flag = PJSUA_CALL_UNHOLD;
    op.opt.textCount = m_account && m_account->isRTTEnabled() ? 1 : 0;

    try {
        reinvite(op);
    } catch (pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to un-hold call:" << err.info();
        return false;
    }

    setIsHolding(false);

    return true;
}

void SIPCall::accept()
{
    if (isDisconnected()) {
        qCWarning(lcSIPCall) << "Cannot accept disconnected call";
        return;
    }

    if (isEstablished()) {
        qCCritical(lcSIPCall) << "Cannot accept call that is already established";
        return;
    }

    if (m_hasAccepted) {
        qCWarning(lcSIPCall) << "Call has already been accepted";
        return;
    }

    if (m_hasRejected) {
        qCWarning(lcSIPCall) << "Call has already been rejected";
        return;
    }

    pj::CallOpParam prm(true);
    prm.opt.textCount = m_account && m_account->isRTTEnabled() ? 1 : 0;

    prm.statusCode = PJSIP_SC_OK;

    try {
        answer(prm);
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "Failed to reject call:" << err.info();
    }

    m_hasAccepted = true;
}

void SIPCall::reject()
{
    if (isDisconnected()) {
        qCWarning(lcSIPCall) << "Cannot reject disconnected call";
        return;
    }

    if (isEstablished()) {
        qCCritical(lcSIPCall) << "Cannot reject call that is already established";
        return;
    }

    if (m_hasAccepted) {
        qCWarning(lcSIPCall) << "Call has already been accepted";
        return;
    }

    if (m_hasRejected) {
        qCWarning(lcSIPCall) << "Call has already been rejected";
        return;
    }

    pj::CallOpParam prm;
    prm.statusCode = PJSIP_SC_DECLINE;

    try {
        answer(prm);
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to reject call:" << err.info();
    }

    m_hasRejected = true;
}

void SIPCall::toggleHoldImpl()
{
    if (m_isHolding) {
        unhold();
    } else {
        hold();
    }
}

void SIPCall::setIsHolding(bool value)
{
    if (m_isHolding != value) {
        if (!value && !SIPCallManager::instance().isConferenceMode()) {
            GlobalCallState::instance().holdAllCalls(this);
        }

        m_isHolding = value;
        Q_EMIT isHoldingChanged();
    }
}

void SIPCall::setIsBlocked(bool value)
{
    if (m_isBlocked != value) {
        m_isBlocked = value;
        Q_EMIT isBlockedChanged();
    }
}

void SIPCall::setContactInfo(const QString &sipUrl, bool isIncoming)
{
    if (m_sipUrl != sipUrl) {
        m_sipUrl = sipUrl;

        endHistoryItem();

        m_contactInfo = PhoneNumberUtil::instance().contactInfoBySipUrl(sipUrl);
        m_isEmergencyCall = PhoneNumberUtil::isEmergencyCallUrl(sipUrl);
        m_contactId = m_contactInfo.contact ? m_contactInfo.contact->id() : "";

        if (!m_contactInfo.isAnonymous) {
            NumberStats::instance().incrementCallCount(m_contactInfo.phoneNumber);
        }

        updateIsBlocked();

        typedef CallHistoryItem::Type Type;

        CallHistoryItem::Types historyType = Type::SIPCall;
        if (isBlocked()) {
            historyType |= Type::IncomingBlocked;
        } else if (!isIncoming) {
            historyType |= Type::Outgoing;
        }

        if (m_isEstablished) {
            historyType |= Type::Established;
        }

        m_historyItem = CallHistory::instance().addHistoryItem(
                historyType, m_account->id(), sipUrl, m_contactId, m_contactInfo.isSipSubscriptable,
                routingHopNumbers());

        Q_EMIT contactChanged();
    }
}

void SIPCall::setQualityLevel(SIPCallManager::QualityLevel qualityLevel)
{
    if (m_qualityLevel != qualityLevel) {
        m_qualityLevel = qualityLevel;
        Q_EMIT qualityLevelChanged();
        Q_EMIT SIPCallManager::instance().qualityLevelChanged(this, qualityLevel);
    }
}

void SIPCall::setSecurityLevel(SIPCallManager::SecurityLevel securityLevel)
{
    if (m_securityLevel != securityLevel) {
        m_securityLevel = securityLevel;
        Q_EMIT securityLevelChanged();
        Q_EMIT SIPCallManager::instance().securityLevelChanged(this, securityLevel);
    }
}

void SIPCall::setIsSignalingEncrypted(bool value)
{
    if (m_signalingEncrypted != value) {
        m_signalingEncrypted = value;
        Q_EMIT isSignalingEncryptedChanged();
        Q_EMIT SIPCallManager::instance().isSignalingEncryptedChanged(this, value);
    }
}

void SIPCall::setIsMediaEncrypted(bool value)
{
    if (m_mediaEncrypted != value) {
        m_mediaEncrypted = value;
        Q_EMIT isMediaEncryptedChanged();
        Q_EMIT SIPCallManager::instance().isMediaEncryptedChanged(this, value);
    }
}

void SIPCall::updateIsBlocked()
{
    bool isBlocked = false;

    const auto &callManager = SIPCallManager::instance();

    if (!m_contactId.isEmpty()) {
        isBlocked = callManager.isContactBlocked(m_contactId);
    }

    if (!isBlocked) {
        const auto contactInfo = PhoneNumberUtil::instance().contactInfoBySipUrl(m_sipUrl);

        if (!contactInfo.isAnonymous) {
            isBlocked = callManager.isPhoneNumberBlocked(contactInfo.phoneNumber);
        }
    }

    setIsBlocked(isBlocked);
}

void SIPCall::updateMutedState()
{
    qt_noop();
}

bool SIPCall::hasCapability(const QString &capability) const
{
    return m_imHandler->hasCapability(capability);
}

bool SIPCall::triggerCapability(const QString &capability)
{
    const bool isJitsiCapability = capability.startsWith("jitsi");
    const bool isNonNegotiatedUpgrade =
            isJitsiCapability && m_imHandler->nonNegotiatedUpgradeEnabled();

    if (m_account && (m_account->isInstantMessagingAllowed() || isNonNegotiatedUpgrade)) {
        if (isJitsiCapability) {
            addCallState(ICallState::State::Migrating);
        }
        return m_imHandler->triggerCapability(capability, m_historyItem);
    }
    return false;
}

bool SIPCall::isEmergencyCall() const
{
    return m_isEmergencyCall;
}

void SIPCall::onCallTransferRequest(pj::OnCallTransferRequestParam &prm)
{
    /* Create new Call for call transfer */
    prm.newCall = new SIPCall(m_account);
    // TODO: account calls[]?
}

void SIPCall::onCallReplaceRequest(pj::OnCallReplaceRequestParam &prm)
{
    /* Create new Call for call replace */
    prm.newCall = new SIPCall(m_account);
    // TODO: account calls[]?
}

void SIPCall::onCallTransferStatus(pj::OnCallTransferStatusParam &prm)
{
    const int code = prm.statusCode;
    const QString reason = QString::fromStdString(prm.reason);

    if (code < 200) {
        prm.cont = true;
        return;
    }

    QPointer<SIPCall> self(this);
    QTimer::singleShot(0, m_account, [self, code, reason]() {
        if (!self) {
            return;
        }
        if (code / 100 == 2) {
            Q_EMIT self->transferSucceeded();
        } else {
            Q_EMIT self->transferFailed(code, reason);
        }
    });
}

void SIPCall::createOngoingCallNotification()
{
    if (PlatformSession::instance().isScreenShareActive()) {
        return;
    }

    pj::CallInfo ci;
    try {
        ci = getInfo();
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to get call info in createOngoingCallNotification: "
                             << err.info();
        return;
    }

    // Create notification text
    const auto contactInfo =
            PhoneNumberUtil::instance().contactInfoBySipUrl(QString::fromStdString(ci.remoteUri));
    const Contact *c = contactInfo.contact;
    QStringList bodyParts;

    const QString title =
            tr("Active call with %1")
                    .arg((c && !c->name().isEmpty()) ? c->name() : contactInfo.phoneNumber);

    if (c && !c->company().isEmpty()) {
        bodyParts.append(c->company());
    }

    auto countries = contactInfo.countries;
    if (!contactInfo.city.isEmpty()) {
        countries.push_front(contactInfo.city);
    }
    if (countries.size()) {
        bodyParts.append(countries.join(", "));
    }

    auto n = new Notification(title, bodyParts.join("\n"), Notification::Priority::normal, false,
                              this);

    QString avatar = c ? c->avatarPath() : "";

    if (avatar.isEmpty()) {
        n->setIcon("call-incoming-symbolic");
    } else {
        n->setIcon(avatar);
        n->setRoundedIcon(true);
    }

    n->setDisplayHint(Notification::tray | Notification::hideContentOnLockScreen);
    n->setCategory("call.ongoing");
    n->addButton(tr("Hang up"), "hangup", "call.hang-up", {});

    QString ref = NotificationManager::instance().add(n);
    connect(n, &Notification::actionInvoked, this, [this, ref](QString action, QVariantList) {
        if (action == "hangup") {
            NotificationManager::instance().remove(ref);

            pj::CallOpParam prm;
            prm.statusCode = PJSIP_SC_OK;
            hangup(prm);
        }
    });
}

void SIPCall::addMetadata(const QString &data)
{
    ResponseLoader loader(data);

    qDeleteAll(m_metadata);
    m_metadata.clear();

    m_metadata = loader.loadResponse();
    if (!m_metadata.empty()) {
        m_hasMetadata = true;
    }

    Q_EMIT metadataChanged();
}

void SIPCall::requestCallDelay(QString digit)
{
    // DMTF
    QString timestamp = QString("%1").arg(QDateTime::currentMSecsSinceEpoch());
    auto &cm = SIPCallManager::instance();
    cm.sendDtmf(m_account->id(), getId(), digit);

    // IM
    pj::SendInstantMessageParam prm;
    prm.contentType = "application/x-www-form-urlencoded";

    QUrlQuery q;
    q.addQueryItem("timestamp", timestamp);
    q.addQueryItem("digit", digit);

    QUrl delayUrl("gonnect:");
    delayUrl.setPath("callDelay");
    delayUrl.setQuery(q);
    prm.content = delayUrl.toString().toStdString();

    try {
        sendInstantMessage(prm);
    } catch (pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to send call delay data:" << err.info();
    }
}

void SIPCall::setCallDelayTx(qint64 timestamp, QString digit)
{
    m_callDelayTx.first = timestamp;
    m_callDelayTx.second = digit;
}

void SIPCall::setCallDelayRx(qint64 timestamp, QString digit)
{
    m_callDelayRx.first = timestamp;
    m_callDelayRx.second = digit;

    if (m_callDelayRx.second != m_callDelayTx.second) {
        m_callDelay = -1;
    } else {
        m_callDelay = m_callDelayRx.first - m_callDelayTx.first;
    }

    Q_EMIT callDelayChanged();
}

void SIPCall::updateRtcpStats()
{
    pj::CallInfo ci;
    try {
        ci = getInfo();
    } catch (pj::Error &err) {
        return;
    }

    for (unsigned i = 0; i < ci.media.size(); ++i) {
        if (ci.media[i].type == PJMEDIA_TYPE_AUDIO) {
            pj::StreamStat st;
            pj::StreamInfo si;

            try {
                st = getStreamStat(i);
                si = getStreamInfo(i);
            } catch (pj::Error &err) {
                continue;
            }

            // Update basic information
            if (m_codec != si.codecName) {
                m_codec = QString::fromStdString(si.codecName);
                m_clockRate = si.codecClockRate;
                setIsMediaEncrypted(si.proto & PJMEDIA_TP_PROFILE_SRTP);
                setIsSignalingEncrypted(m_account->isSignalingEncrypted());
            }

            m_mosTx = calculateMos(st.rtcp.txStat, st.rtcp.rttUsec.last, m_jitterTx, m_effDelayTx,
                                   m_lastLossTx, m_lastPktTx);
            m_mosRx = calculateMos(st.rtcp.rxStat, st.rtcp.rttUsec.last, m_jitterRx, m_effDelayRx,
                                   m_lastLossRx, m_lastPktRx);

            // Go for RTCP XR information - if available
            pjsua_call_info pj_ci;
            pjsua_call_get_info(getId(), &pj_ci);

            pjsua_call *call = &pjsua_var.calls[getId()];
            pjsua_call_media *call_med = &call->media[i];

            qCDebug(lcSIPCall) << "---- Call quality info for media #" << i << "----";

#if defined(PJMEDIA_HAS_RTCP_XR) && (PJMEDIA_HAS_RTCP_XR != 0)
            pjmedia_rtcp_xr_stat xr_stat;
            if (pjmedia_stream_get_stat_xr(call_med->strm.a.stream, &xr_stat) == PJ_SUCCESS
                && xr_stat.tx.voip_mtc.mos_lq != 127) {

                m_mosTxLq = xr_stat.tx.voip_mtc.mos_lq;
                m_mosRxLq = xr_stat.rx.voip_mtc.mos_lq;
                m_mosTxCq = xr_stat.tx.voip_mtc.mos_cq;
                m_mosRxCq = xr_stat.rx.voip_mtc.mos_cq;
                m_jitterBufferTxDelay = double(xr_stat.tx.voip_mtc.jb_nom) / 1000.0;
                m_jitterBufferRxDelay = double(xr_stat.rx.voip_mtc.jb_nom) / 1000.0;

                m_rtt = double(xr_stat.rtt.last) / 1000.0;
                m_lossRateTx = xr_stat.tx.voip_mtc.loss_rate;
                m_lossRateRx = xr_stat.rx.voip_mtc.loss_rate;

                qCDebug(lcSIPCall)
                        << "- RTCP-XR TX -> mosLQ:" << m_mosTxLq << "mosCQ:" << m_mosTxCq
                        << "jitter:" << m_jitterBufferTxDelay << "loss rate:" << m_lossRateTx;
                qCDebug(lcSIPCall)
                        << "- RTCP-XR RX -> mosLQ:" << m_mosRxLq << "mosCQ:" << m_mosRxCq
                        << "jitter:" << m_jitterBufferRxDelay << "loss rate:" << m_lossRateRx;
                qCDebug(lcSIPCall) << "- RTCP-XR RTT" << m_rtt;
            }
#endif

            qCDebug(lcSIPCall) << "- RTCP TX -> mos:" << m_mosTx << "loss:" << (100 * m_lossTx)
                               << "jitter:" << m_jitterTx << "effective delay:" << m_effDelayTx;
            qCDebug(lcSIPCall) << "- RTCP RX -> mos:" << m_mosRx << "loss:" << (100 * m_lossRx)
                               << "jitter:" << m_jitterRx << "effective delay:" << m_effDelayRx;

            double mos = std::min(m_mosTx, m_mosRx);
            if (mos >= 4.0) {
                setQualityLevel(SIPCallManager::QualityLevel::High);
            } else if (mos < 4.0 && mos >= 3.5) {
                setQualityLevel(SIPCallManager::QualityLevel::Medium);
            } else {
                setQualityLevel(SIPCallManager::QualityLevel::Low);
            }

            if (m_mediaEncrypted && m_signalingEncrypted) {
                setSecurityLevel(SIPCallManager::SecurityLevel::High);
            } else if (m_mediaEncrypted || m_signalingEncrypted) {
                setSecurityLevel(SIPCallManager::SecurityLevel::Medium);
            } else {
                setSecurityLevel(SIPCallManager::SecurityLevel::Low);
            }

            Q_EMIT callQualityInfoChanged();
            Q_EMIT SIPCallManager::instance().callQualityInfoChanged(this);
            Q_EMIT rtcpStatsChanged();

            // Look at first audio stream, only
            break;
        }
    }
}

void SIPCall::endHistoryItem()
{
    if (!m_historyItem) {
        return;
    }

    if (m_wasEstablished) {
        m_historyItem->endCall();
    } else {
        m_historyItem->endUnansweredCall();
    }
}

float SIPCall::calculateMos(const pj::RtcpStreamStat &stat, int rttLast, double &jitter,
                            double &effectiveDelay, quint32 &lastPkt, quint32 &lastLoss)
{
    double loss = 0.0;

    if (stat.pkt != lastPkt) {
        loss = 100.0 * (double)(stat.loss - lastLoss) / (double)(stat.pkt - lastPkt);
    }

    jitter = stat.jitterUsec.last / 1000.0;
    double rtt = rttLast / 1000.0;

    lastLoss = stat.loss;
    lastPkt = stat.pkt;

    effectiveDelay = rtt / 2.0 + (jitter * 2.0) + 10.0;

    // R-factor base value
    double R = 93.2;

    // Remove delay
    if (effectiveDelay > 160.0) {
        R -= (effectiveDelay - 120.0) / 10.0;
    } else {
        R -= effectiveDelay / 40.0;
    }

    // Remove loss
    R -= loss;

    // Adjust to mos scale
    if (R < 0) {
        return 1.0f;
    }
    if (R > 100) {
        return 4.5f;
    }

    return 1.0f + (0.035f * R) + (0.000007f * R * (R - 60.0f) * (100.0f - R));
}

QStringList SIPCall::routingHopNumbers() const
{
    QStringList hops;
    hops.reserve(m_callRoutingHops.size());
    std::ranges::transform(std::as_const(m_callRoutingHops), std::back_inserter(hops),
                           [](const SIPCallRoutingHop &hop) -> QString {
                               return PhoneNumberUtil::numberFromSipUrl(hop.uri);
                           });
    return hops;
}

void SIPCall::parseCallInfo(const pjsip_msg *msg)
{
    static const pj_str_t callInfoName = { const_cast<char *>("Call-Info"), 9 };

    if (!msg) {
        return;
    }

    QStringList callInfoHeaders;

    for (const pjsip_hdr *hdr = msg->hdr.next; hdr != &msg->hdr; hdr = hdr->next) {
        if (pj_stricmp(&hdr->name, &callInfoName) != 0) {
            continue;
        }

        const auto *gs = reinterpret_cast<const pjsip_generic_string_hdr *>(hdr);
        callInfoHeaders.append(
                QString::fromUtf8(gs->hvalue.ptr, static_cast<int>(gs->hvalue.slen)));
    }

    if (callInfoHeaders.isEmpty()) {
        return;
    }

    const auto info = SIPCallInfo::parse(callInfoHeaders);
    if (!info.isValid()) {
        return;
    }

    setCallInfoSecurity(info.security());
    setCallInfoUiState(info.uiState());
    setCallInfoPriority(info.priority());

    // Don't overwrite with empty gci
    auto gci = info.gci();
    if (!gci.isEmpty() && m_callInfoGci != gci) {
        m_callInfoGci = gci;
        qCDebug(lcSIPCall) << "call belongs to PBX call group" << m_callInfoGci;
        Q_EMIT callInfoGciChanged();
    }
}

void SIPCall::setCallInfoSecurity(SIPCallInfo::Security value)
{
    if (m_callInfoSecurity != value) {
        qCInfo(lcSIPCall) << "call security received:" << SIPCallInfo::securityToString(value);

        m_callInfoSecurity = value;
        Q_EMIT callInfoSecurityChanged();
    }
}

void SIPCall::setCallInfoPriority(SIPCallInfo::Priority value)
{
    if (m_callInfoPriority != value) {
        qCInfo(lcSIPCall) << "call priority received:" << SIPCallInfo::priorityToString(value);

        m_callInfoPriority = value;
        Q_EMIT callInfoPriorityChanged();
    }
}

void SIPCall::setCallInfoUiState(SIPCallInfo::UiState value)
{
    if (m_callInfoUiState != value) {
        qCInfo(lcSIPCall) << "received ui-state:" << SIPCallInfo::uiStateToString(value);

        const auto previous = m_callInfoUiState;
        m_callInfoUiState = value;

        if (!m_isSilent) {
            auto &ringer = RingToneFactory::instance();

            if (previous == SIPCallInfo::UiState::Ringout) {
                ringer.ringingTone()->stop();
            } else if (previous == SIPCallInfo::UiState::Busy) {
                ringer.busyTone()->stop();
            }

            switch (value) {
            case SIPCallInfo::UiState::Ringout:
                ringer.ringingTone()->start();
                break;
            case SIPCallInfo::UiState::Busy:
                ringer.busyTone()->start(5);
                break;
            case SIPCallInfo::UiState::None:
                break;
            }
        }

        Q_EMIT callInfoUiStateChanged();
    }
}

void SIPCall::parseRemotePartyId(const pjsip_msg *msg)
{
    static const pj_str_t rpidName = { const_cast<char *>("Remote-Party-ID"), 15 };

    if (!msg) {
        return;
    }

    QStringList headers;

    for (const pjsip_hdr *hdr = msg->hdr.next; hdr != &msg->hdr; hdr = hdr->next) {
        if (pj_stricmp(&hdr->name, &rpidName) != 0) {
            continue;
        }

        const auto *gs = reinterpret_cast<const pjsip_generic_string_hdr *>(hdr);
        headers.append(QString::fromUtf8(gs->hvalue.ptr, static_cast<int>(gs->hvalue.slen)));
    }

    if (headers.isEmpty()) {
        return;
    }

    const auto parties = SIPRemotePartyId::parse(headers);
    if (parties.isEmpty()) {
        return;
    }

    pj::CallInfo ci;
    try {
        ci = getInfo();
    } catch (const pj::Error &err) {
        qCWarning(lcSIPCall) << "failed to get call info in parseRemotePartyId:" << err.info();
        return;
    }

    const bool weAreCaller = ci.role == PJSIP_ROLE_UAC;
    const auto wanted =
            weAreCaller ? SIPRemotePartyId::Party::Called : SIPRemotePartyId::Party::Calling;

    const SIPRemotePartyId *chosen = &parties.first();
    for (const auto &candidate : std::as_const(parties)) {
        if (candidate.party() == wanted) {
            chosen = &candidate;
            break;
        }
    }

    if (chosen->isNumberRestricted()) {
        qCDebug(lcSIPCall) << "Remote-Party-ID is fully restricted (privacy="
                           << SIPRemotePartyId::privacyToString(chosen->privacy()) << ")";
        return;
    }

    const QString identity = chosen->uri();
    if (identity.isEmpty() || identity == m_sipUrl) {
        return;
    }

    qCDebug(lcSIPCall).nospace() << "Remote-Party-ID update: " << identity << " (privacy="
                                 << SIPRemotePartyId::privacyToString(chosen->privacy())
                                 << ", screened=" << chosen->isScreened() << ")";

    setContactInfo(identity, !weAreCaller);
}

void SIPCall::bindDialogTransport(const pjsip_rx_data *rdata)
{
    if (!m_account || !m_account->isCiscoDevice() || !rdata || !rdata->tp_info.transport) {
        return;
    }

    const int callId = getId();
    if (callId < 0 || callId >= static_cast<int>(pjsua_var.ua_cfg.max_calls)) {
        return;
    }

    pjsua_call *call = &pjsua_var.calls[callId];
    if (!call->inv || !call->inv->dlg) {
        return;
    }

    if (call->inv->dlg->tp_sel.type == PJSIP_TPSELECTOR_TRANSPORT) {
        return;
    }

    pjsip_tpselector sel;
    pj_bzero(&sel, sizeof(sel));
    sel.type = PJSIP_TPSELECTOR_TRANSPORT;
    sel.u.transport = rdata->tp_info.transport;

    const pj_status_t status = pjsip_dlg_set_transport(call->inv->dlg, &sel);
    if (status != PJ_SUCCESS) {
        qCWarning(lcSIPCall) << "failed to pin dialog to established transport";
        return;
    }

    qCInfo(lcSIPCall) << "pinned dialog to established transport"
                      << rdata->tp_info.transport->obj_name;
}

void SIPCall::addCiscoRemoteCcHeader(pj::CallOpParam &op, const char *feature) const
{
    if (!m_account || !m_account->isCiscoDevice() || !m_account->isCiscoRemoteCcHoldEnabled()) {
        return;
    }

    pj::SipHeader header;
    header.hName = "Call-Info";
    header.hValue = std::string("<urn:X-cisco-remotecc:") + feature + ">";
    op.txOption.headers.push_back(header);
}

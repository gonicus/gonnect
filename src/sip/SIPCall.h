#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QDateTime>
#include <QTimer>
#include <pjsua2.hpp>

#include "ICallState.h"
#include "ResponseItem.h"
#include "SIPCallInfo.h"
#include "SIPCallManager.h"
#include "SIPCallRoutingHop.h"

class SIPAccount;
class CallHistoryItem;
class IMHandler;
class Sniffer;

class SIPCall : public ICallState, public pj::Call
{
    Q_OBJECT
    Q_DISABLE_COPY(SIPCall)

public:
    explicit SIPCall(SIPAccount *account, int callId = PJSUA_INVALID_ID,
                     const QString &contactId = "", bool silent = false);
    ~SIPCall();

    void onCallState(pj::OnCallStateParam &prm) override;
    void onCallTransferRequest(pj::OnCallTransferRequestParam &prm) override;
    void onCallReplaceRequest(pj::OnCallReplaceRequestParam &prm) override;
    void onCallTransferStatus(pj::OnCallTransferStatusParam &prm) override;
    void onCallMediaState(pj::OnCallMediaStateParam &prm) override;
    void onInstantMessage(pj::OnInstantMessageParam &prm) override;
    void onInstantMessageStatus(pj::OnInstantMessageStatusParam &prm) override;
    void onDtmfDigit(pj::OnDtmfDigitParam &prm) override;
    void onCallTsxState(pj::OnCallTsxStateParam &prm) override;
    void onCallRxText(pj::OnCallRxTextParam &prm) override;

    SIPAccount *account() const { return m_account; };
    pj::AudioMedia *audioMedia() const;

    bool hasCapability(const QString &capability) const;
    bool triggerCapability(const QString &capability);

    QString notificationRef() { return m_notificationRef; }
    void setNotificationRef(const QString &ref) { m_notificationRef = ref; }

    QString sipUrl() const { return m_sipUrl; }
    bool isEmergencyCall() const;
    void setIncoming(bool flag) { m_incoming = flag; }
    bool isIncoming() const { return m_incoming; }

    void parseCallRouting(pjsip_msg *msg);
    void parseCallInfo(const pjsip_msg *msg);
    void parseRemotePartyId(const pjsip_msg *msg);
    void setInTransfer(bool flag) { m_inTransfer = flag; }
    bool isIntransfer() const { return m_inTransfer; }

    void call(const QString &dst_uri, const pj::CallOpParam &prm);
    void setPostDialDtmf(const QString &dtmf) { m_postTask = dtmf; }

    void addMetadata(const QString &data);
    bool hasMetadata() const { return m_hasMetadata; }
    QList<ResponseItem *> metadata() { return m_metadata; };

    void requestCallDelay(QString digit);

    void setCallDelayTx(qint64 timestamp, QString digit);
    void setCallDelayRx(qint64 timestamp, QString digit);

    bool hold();
    bool unhold();
    bool isHolding() const { return m_isHolding; }

    bool isSilent() const { return m_isSilent; }
    bool isBlocked() const { return m_isBlocked; }

    void accept();
    void reject();

    bool isInProgress() const { return m_isInProgress; }
    bool isEstablished() const { return m_isEstablished; }
    bool isDisconnected() const { return m_isDisconnected; }

    /// The time when the call was established (i.e. answered); invalid QDateTime if not established
    QDateTime establishedTime() const { return m_establishedTime; }

    int callDelay() const { return m_callDelay; }

    bool earlyCallState() const { return m_earlyCallState; }

    ContactInfo remoteContactInfo() const override { return m_contactInfo; }

    SIPCallManager::QualityLevel qualityLevel() const { return m_qualityLevel; }
    SIPCallManager::SecurityLevel securityLevel() const { return m_securityLevel; }
    bool isSignalingEncrypted() const { return m_signalingEncrypted; }
    bool isMediaEncrypted() const { return m_mediaEncrypted; }

    bool priorityOverride() const
    {
        return isEmergencyCall() || SIPCallInfo::isPriorityOverride(m_callInfoPriority);
    }

    QList<SIPCallRoutingHop> routingHops() const { return m_callRoutingHops; }

    /// \name SIP call quality information
    ///@{

    QString codec() const { return m_codec; }
    quint32 codecClockRate() const { return m_clockRate; }

    double txMos() const { return m_mosTx; }
    double txLossRate() const { return m_lossRateTx; }
    double txJitter() const { return m_jitterTx; }
    double txEffectiveDelay() const { return m_effDelayTx; }

    double rxMos() const { return m_mosRx; }
    double rxLossRate() const { return m_lossRateRx; }
    double rxJitter() const { return m_jitterRx; }
    double rxEffectiveDelay() const { return m_effDelayRx; }

    bool hasRtt() const { return m_hasRtt; }

    void rttSend(const QString &text);
    void rttSendLineSeperator();
    void rttSendCRLF();
    void rttSendBackspace();
    void rttSendBell();

Q_SIGNALS:
    void callQualityInfoChanged();

    ///@}

protected:
    void toggleHoldImpl() override;

Q_SIGNALS:
    void missed();
    void ringing();
    void establishedChanged();
    void transferSucceeded();
    void transferFailed(int statusCode, QString reason);
    void earlyCallStateChanged();
    void isHoldingChanged();
    void isBlockedChanged();
    void capabilitiesChanged();
    void contactChanged();
    void metadataChanged();
    void callDelayChanged();
    void rtcpStatsChanged();
    void qualityLevelChanged();
    void securityLevelChanged();
    void isSignalingEncryptedChanged();
    void isMediaEncryptedChanged();
    void hasRttChanged();

    void rttAttention();
    void rttBubbleChanged(QString &text);
    void rttBubbleCommitted(QString &text);

    void callInfoGciChanged();
    void callInfoSecurityChanged();
    void callInfoUiStateChanged();
    void callInfoPriorityChanged();

private Q_SLOTS:
    void updateIsBlocked();
    void updateMutedState();
    void updateRtcpStats();

private:
    void endHistoryItem();
    void setIsHolding(bool value);
    void setIsBlocked(bool value);
    void setContactInfo(const QString &sipUrl, bool isIncoming = true);
    void setQualityLevel(SIPCallManager::QualityLevel qualityLevel);
    void setSecurityLevel(SIPCallManager::SecurityLevel securityLevel);
    void setIsSignalingEncrypted(bool value);
    void setIsMediaEncrypted(bool value);

    SIPCallInfo::Security callInfoSecurity() const { return m_callInfoSecurity; }
    SIPCallInfo::UiState callInfoUiState() const { return m_callInfoUiState; }
    SIPCallInfo::Priority callInfoPriority() const { return m_callInfoPriority; }
    QString callInfoGci() const { return m_callInfoGci; }

    void setCallInfoSecurity(SIPCallInfo::Security value);
    void setCallInfoUiState(SIPCallInfo::UiState value);
    void setCallInfoPriority(SIPCallInfo::Priority value);
    void createOngoingCallNotification();

    void addCiscoRemoteCcHeader(pj::CallOpParam &op, const char *feature) const;

    void bindDialogTransport(const pjsip_rx_data *rdata);

    float calculateMos(const pj::RtcpStreamStat &stat, int rttLast, double &jitter,
                       double &effectiveDelay, quint32 &lastPkt, quint32 &lastLoss);
    QStringList routingHopNumbers() const;

    QList<SIPCallRoutingHop> m_callRoutingHops;

    QTimer m_statsTimer;
    QTimer m_rttTimeoutTimer;
    ContactInfo m_contactInfo;
    SIPAccount *m_account = nullptr;
    QPointer<CallHistoryItem> m_historyItem;
    QDateTime m_establishedTime;

    QList<ResponseItem *> m_metadata;

    QTimer m_callDelayCycleTimer;
    QPair<qint64, QString> m_callDelayTx;
    QPair<qint64, QString> m_callDelayRx;
    int m_callDelayCounter = 0;
    int m_callDelay = -1;

    pj::AudioMedia *m_aud_med = nullptr;
    IMHandler *m_imHandler = nullptr;
    Sniffer *m_sniffer = nullptr;

    bool m_incoming = false;
    bool m_inTransfer = false;
    bool m_isEstablished = false;
    bool m_isDisconnected = false;
    bool m_wasEstablished = false;
    bool m_managerNotified = false;
    bool m_isHolding = false;
    bool m_earlyCallState = false;
    bool m_isSilent = false;
    bool m_isBlocked = false;
    bool m_isEmergencyCall = false;
    bool m_hasMetadata = false;
    bool m_hasAccepted = false;
    bool m_hasRejected = false;
    bool m_hasRtt = false;
    bool m_isInProgress = false;

    QString m_sipUrl;
    QString m_contactId;
    QString m_notificationRef;
    QString m_postTask;

    QString m_currentRttBubble;
    QString m_callInfoGci;

    SIPCallManager::QualityLevel m_qualityLevel = SIPCallManager::QualityLevel::High;
    SIPCallManager::SecurityLevel m_securityLevel = SIPCallManager::SecurityLevel::High;

    SIPCallInfo::UiState m_callInfoUiState = SIPCallInfo::UiState::None;
    SIPCallInfo::Security m_callInfoSecurity = SIPCallInfo::Security::Unknown;
    SIPCallInfo::Priority m_callInfoPriority = SIPCallInfo::Priority::Normal;

    QString m_codec;
    quint32 m_clockRate = 0;
    quint32 m_lastLossRx = 0;
    quint32 m_lastPktRx = 0;
    quint32 m_lastLossTx = 0;
    quint32 m_lastPktTx = 0;

    int m_lastRttSequence = -1;

    double m_mosRx = 0;
    double m_mosTx = 0;
    double m_lossTx = 0;
    double m_lossRx = 0;
    double m_jitterTx = 0;
    double m_jitterRx = 0;
    double m_effDelayTx = 0;
    double m_effDelayRx = 0;
    double m_mosTxLq = 0;
    double m_mosRxLq = 0;
    double m_mosTxCq = 0;
    double m_mosRxCq = 0;
    double m_jitterBufferTxDelay = 0;
    double m_jitterBufferRxDelay = 0;

    double m_rtt = 0;
    double m_lossRateTx = 0;
    double m_lossRateRx = 0;

    bool m_signalingEncrypted = false;
    bool m_mediaEncrypted = false;
};

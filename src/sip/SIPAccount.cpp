#include <QLoggingCategory>
#include <QRegularExpression>
#include <algorithm>
#include "SIPAccount.h"
#include "SIPManager.h"
#include "SIPCallManager.h"
#include "SIPBuddy.h"
#include "SIPRemoteCc.h"
#include "SIPSharedLine.h"
#include "PreferredIdentity.h"
#include "PhoneNumberUtil.h"
#include "ErrorBus.h"
#include "Credentials.h"
#include "EnumTranslation.h"
#include "GlobalStateAggregator.h"

Q_LOGGING_CATEGORY(lcSIPAccount, "gonnect.sip.account")

intptr_t SIPAccount::runningMessageIndex = 0;

SIPAccount::SIPAccount(const QString &group, QObject *parent)
    : QObject(parent), Account(), m_account(group)
{
    connect(this, &SIPAccount::isRegisteredChanged, this,
            &SIPAccount::updatePresenceStateForwarding);
}

void SIPAccount::initialize()
{

    bool ok = false;
    static QRegularExpression sipURI = QRegularExpression("^(sips?):([^@]+)(?:@(.+))?$");

    m_settings.beginGroup(m_account);

    m_shallNegotiateCapabilities = m_settings.value("negotiateCapabilities", true).toBool();
    m_useInstantMessagingWithoutCheck =
            m_settings.value("useInstantMessagingWithoutCheck", false).toBool();
    m_accountConfig.presConfig.publishEnabled = m_settings.value("publishEnabled", true).toBool();

    QString transport = m_settings.value("transport", "tls").toString();
    if (transport == "tls") {
        m_transportType = TRANSPORT_TYPE::TLS;
    } else if (transport == "udp") {
        m_transportType = TRANSPORT_TYPE::UDP;
    } else if (transport == "tcp") {
        m_transportType = TRANSPORT_TYPE::TCP;
    } else {
        qCCritical(lcSIPAccount) << "invalid transport [tcp, udp, tls]:" << transport;
        Q_EMIT initialized(false);
        return;
    }

    static const QRegularExpression macRegex("^[0-9A-Fa-f]{12}$");
    m_ciscoDeviceMac = m_settings.value("ciscoDeviceMac", "").toString();
    if (!m_ciscoDeviceMac.isEmpty() && !macRegex.match(m_ciscoDeviceMac).hasMatch()) {
        qCCritical(lcSIPAccount) << "invalid ciscoDeviceMac [12 digits hex]:" << m_ciscoDeviceMac;
        Q_EMIT initialized(false);
        return;
    }

    const bool isCisco = !m_ciscoDeviceMac.isEmpty();
    if (isCisco) {
        const QString holdType = m_settings.value("ciscoHoldType", "rfc3264").toString().toLower();
        if (holdType == "rfc2543") {
            m_accountConfig.callConfig.holdType = PJSUA_CALL_HOLD_TYPE_RFC2543;
        } else if (holdType == "rfc3264") {
            m_accountConfig.callConfig.holdType = PJSUA_CALL_HOLD_TYPE_RFC3264;
        } else {
            qCWarning(lcSIPAccount)
                    << "invalid ciscoHoldType" << holdType << "- using rfc3264 (sendonly)";
            m_accountConfig.callConfig.holdType = PJSUA_CALL_HOLD_TYPE_RFC3264;
        }

        m_ciscoRemoteCcHoldEnabled = m_settings.value("ciscoRemoteCcHold", true).toBool();

        registerCiscoSupportedCapability();
    }

    m_ciscoSharedLineEnabled = m_settings.value("ciscoSharedLine", false).toBool();
    if (m_ciscoSharedLineEnabled && !isCisco) {
        qCWarning(lcSIPAccount) << "ignoring ciscoSharedLine - no ciscoDeviceMac set";
        m_ciscoSharedLineEnabled = false;
    }

    QString net = m_settings.value("network", "auto").toString();
    if (net == "auto") {
        m_transportNet = TRANSPORT_NET::AUTO;
    } else if (net == "ipv4") {
        m_transportNet = TRANSPORT_NET::IPv4;
    } else if (net == "ipv6") {
        m_transportNet = TRANSPORT_NET::IPv6;
    } else {
        qCCritical(lcSIPAccount) << "invalid transport [auto, ipv4, ipv6]:" << transport;
        Q_EMIT initialized(false);
        return;
    }

    QString userUri = m_settings.value("userUri", "").toString();
    if (!userUri.isEmpty()) {
        if (!sipURI.match(userUri).hasMatch()) {
            qCCritical(lcSIPAccount) << "'userUri' is no valid SIP URI:" << userUri;
            ErrorBus::instance().addFatalError(
                    tr("'userUri' is no valid SIP URI: %1").arg(userUri));
            Q_EMIT initialized(false);
            return;
        }

        m_accountConfig.idUri = userUri.toStdString();
    } else {
        qCCritical(lcSIPAccount) << "'userUri' is required";
        ErrorBus::instance().addFatalError(tr("'userUri' is required"));
        Q_EMIT initialized(false);
        return;
    }

    QString voiceMailUri = m_settings.value("voiceMailUri", "").toString();
    if (!voiceMailUri.isEmpty()) {
        if (!sipURI.match(voiceMailUri).hasMatch()) {
            qCCritical(lcSIPAccount) << "'voiceMailUri' is no valid SIP URI:" << voiceMailUri;
            ErrorBus::instance().addFatalError(
                    tr("'voiceMailUri' is no valid SIP URI: %1").arg(voiceMailUri));
            Q_EMIT initialized(false);
            return;
        }

        m_voiceMailUri = voiceMailUri;
    }

    QString registrarUri = m_settings.value("registrarUri", "").toString();
    if (!registrarUri.isEmpty()) {
        m_domain = sipURI.match(registrarUri).captured(2);

        if (!sipURI.match(registrarUri).hasMatch()) {
            qCCritical(lcSIPAccount) << "'registrarUri' is no valid SIP URI:" << registrarUri;
            ErrorBus::instance().addFatalError(
                    tr("'registrarUri' is no valid SIP URI: %1").arg(registrarUri));
            Q_EMIT initialized(false);
            return;
        }

        registrarUri = addTransport(registrarUri);

        // Configure retry intervals to be more responsive for UI use
        m_accountConfig.regConfig.retryIntervalSec = 10;
        m_accountConfig.regConfig.firstRetryIntervalSec = 3;
        m_accountConfig.regConfig.randomRetryIntervalSec = 4;
        m_accountConfig.regConfig.registrarUri = registrarUri.toStdString();

        unsigned registrationTimeout = m_settings.value("registrationTimeout", 0).toUInt(&ok);
        if (!ok) {
            qCCritical(lcSIPAccount) << "invalid value for 'registrationTimeout':"
                                     << m_settings.value("registrationTimeout");
            Q_EMIT initialized(false);
            return;
        }
        if (registrationTimeout > 0) {
            m_accountConfig.regConfig.timeoutSec = registrationTimeout;
        }
    } else {
        qCCritical(lcSIPAccount) << "'registrarUri' is required";
        ErrorBus::instance().addFatalError(tr("'registrarUri' is required"));
        Q_EMIT initialized(false);
        return;
    }

    QStringList proxies = m_settings.value("proxies").toStringList();

    for (auto &proxy : std::as_const(proxies)) {
        if (!sipURI.match(proxy).hasMatch()) {
            qCCritical(lcSIPAccount) << "'proxies' contains invalid SIP URI entry:" << proxy;
            ErrorBus::instance().addFatalError(
                    tr("'proxies' contains invalid SIP URI entry: %1").arg(proxy));
            Q_EMIT initialized(false);
            return;
        }

        QString _proxy = addTransport(proxy);
        m_accountConfig.sipConfig.proxies.push_back(_proxy.toStdString());
    }

    QString srtpUse = m_settings.value("srtpUse").toString();
    pjmedia_srtp_use srtpUseValue = PJSUA_DEFAULT_USE_SRTP;
    if (!srtpUse.isEmpty()) {
        if (srtpUse == "mandatory") {
            srtpUseValue = PJMEDIA_SRTP_MANDATORY;
        } else if (srtpUse == "optional") {
            srtpUseValue = PJMEDIA_SRTP_OPTIONAL;
        } else if (srtpUse == "disabled") {
            srtpUseValue = PJMEDIA_SRTP_DISABLED;
        } else {
            qCCritical(lcSIPAccount)
                    << "invalid value for 'srtpUse' [disabled, optional, mandatory]:" << srtpUse;
            Q_EMIT initialized(false);
            return;
        }
    }
    m_accountConfig.mediaConfig.srtpUse = srtpUseValue;

    bool enableMwiConfig = m_settings.value("enableMwiConfig", true).toBool();
    if (enableMwiConfig) {
        m_accountConfig.mwiConfig.enabled = true;
        m_accountConfig.mwiConfig.expirationSec = 3600;
    }

    int rtpPort = m_settings.value("rtpPort", 0).toInt(&ok);
    if (!ok) {
        qCCritical(lcSIPAccount) << "invalid value for 'rtpPort':" << rtpPort;
        Q_EMIT initialized(false);
        return;
    }
    if (rtpPort != 0) {
        m_accountConfig.mediaConfig.transportConfig.port = rtpPort;
    }

    int rtpPortRange = m_settings.value("rtpPortRange", 0).toInt(&ok);
    if (!ok) {
        qCCritical(lcSIPAccount) << "invalid value for 'rtpPortRange':" << rtpPort;
        Q_EMIT initialized(false);
        return;
    }
    if (rtpPortRange != 0) {
        m_accountConfig.mediaConfig.transportConfig.portRange = rtpPortRange;
    }

    m_accountConfig.mediaConfig.transportConfig.randomizePort =
            m_settings.value("randomizeRtpPorts", false).toBool();

    m_rttEnabled = m_settings.value("realTimeText", false).toBool();

    // Tweak IPv6 account settings
    if (m_transportNet == TRANSPORT_NET::IPv4) {
        m_accountConfig.sipConfig.ipv6Use = PJSUA_IPV6_DISABLED;
        m_accountConfig.mediaConfig.ipv6Use = PJSUA_IPV6_DISABLED;
    } else if (m_transportNet == TRANSPORT_NET::IPv6) {
        m_accountConfig.sipConfig.ipv6Use = PJSUA_IPV6_ENABLED_USE_IPV6_ONLY;
        m_accountConfig.mediaConfig.ipv6Use = PJSUA_IPV6_ENABLED_USE_IPV6_ONLY;
    } else if (m_transportNet == TRANSPORT_NET::AUTO) {
        m_accountConfig.sipConfig.ipv6Use = PJSUA_IPV6_ENABLED_PREFER_IPV6;
        m_accountConfig.mediaConfig.ipv6Use = PJSUA_IPV6_ENABLED_PREFER_IPV6;
    }

    int srtpSecureSignaling =
            m_settings.value("srtpSecureSignaling", PJSUA_DEFAULT_SRTP_SECURE_SIGNALING).toInt(&ok);
    if (!ok) {
        qCCritical(lcSIPAccount) << "invalid value for 'srtpSecureSignaling' [0, 1 ,2]:"
                                 << srtpSecureSignaling;
        Q_EMIT initialized(false);
        return;
    }
    m_accountConfig.mediaConfig.srtpSecureSignaling = srtpSecureSignaling;

    bool lockCodecEnabled = m_settings.value("lockCodecEnabled").toBool();
    m_accountConfig.mediaConfig.lockCodecEnabled = lockCodecEnabled;

    // Transport
    int port = m_settings.value("port", isCisco ? 0 : 5061).toInt(&ok);
    if (!ok) {
        qCCritical(lcSIPAccount) << "invalid value for 'port':" << port;
        Q_EMIT initialized(false);
        return;
    }
    m_transportConfig.port = port;

    int portRange = m_settings.value("portRange", isCisco ? 0 : 10).toInt(&ok);
    if (!ok) {
        qCCritical(lcSIPAccount) << "invalid value for 'portRange':" << portRange;
        Q_EMIT initialized(false);
        return;
    }
    m_transportConfig.portRange = portRange;

    m_transportConfig.randomizePort = m_settings.value("randomizePorts", false).toBool();

    QString caListFile = m_settings.value("caListFile").toString();
    if (!caListFile.isEmpty()) {
        m_transportConfig.tlsConfig.CaListFile = caListFile.toStdString();
    }

    QString certFile = m_settings.value("certFile").toString();
    if (!certFile.isEmpty()) {
        m_transportConfig.tlsConfig.certFile = certFile.toStdString();
    }

    QString privKeyFile = m_settings.value("privateKeyFile").toString();
    if (!privKeyFile.isEmpty()) {
        m_transportConfig.tlsConfig.privKeyFile = privKeyFile.toStdString();
    }

    m_transportConfig.tlsConfig.verifyServer = m_settings.value("verifyServer", true).toBool();

    if (!activateTransports()) {
        Q_EMIT initialized(false);
        return;
    }

    // NAT config
    if (m_settings.contains("sipStunUse")) {
        m_accountConfig.natConfig.sipStunUse = m_settings.value("sipStunUse").toBool()
                ? PJSUA_STUN_RETRY_ON_FAILURE
                : PJSUA_STUN_USE_DISABLED;
    }
    if (m_settings.contains("mediaStunUse")) {
        m_accountConfig.natConfig.mediaStunUse = m_settings.value("mediaStunUse").toBool()
                ? PJSUA_STUN_RETRY_ON_FAILURE
                : PJSUA_STUN_USE_DISABLED;
    }
    if (m_settings.contains("sipUpnpUse")) {
        m_accountConfig.natConfig.sipUpnpUse = m_settings.value("sipUpnpUse").toBool()
                ? PJSUA_UPNP_USE_DEFAULT
                : PJSUA_UPNP_USE_DISABLED;
    }
    if (m_settings.contains("nat64Opt")) {
        m_accountConfig.natConfig.nat64Opt =
                m_settings.value("nat64Opt").toBool() ? PJSUA_NAT64_ENABLED : PJSUA_NAT64_DISABLED;
    }

    unsigned contactRewriteUse = m_settings.value("contactRewriteUse", 0).toUInt(&ok);
    if (ok && contactRewriteUse < 3) {
        m_accountConfig.natConfig.contactRewriteUse = contactRewriteUse;
    } else {
        qCCritical(lcSIPAccount) << "invalid value for 'contactRewriteUse' [0,1,2]:"
                                 << contactRewriteUse;
        Q_EMIT initialized(false);
        return;
    }
    if (m_settings.contains("contactUseSrcPort")) {
        m_accountConfig.natConfig.contactUseSrcPort =
                m_settings.value("contactUseSrcPort").toBool();
    }
    QString contactRewriteMethod = m_settings.value("contactRewriteMethod").toString();
    if (!contactRewriteMethod.isEmpty()) {
        if (contactRewriteMethod == "always-update") {
            m_accountConfig.natConfig.contactRewriteMethod = PJSUA_CONTACT_REWRITE_ALWAYS_UPDATE;
        } else if (contactRewriteMethod == "no-unreg") {
            m_accountConfig.natConfig.contactRewriteMethod = PJSUA_CONTACT_REWRITE_NO_UNREG;
        } else {
            qCCritical(lcSIPAccount)
                    << "invalid value for 'contactRewriteMethod' [always-update,no-unreg]:"
                    << contactRewriteMethod;
            Q_EMIT initialized(false);
            return;
        }
    }

    if (m_settings.contains("iceEnabled")) {
        m_accountConfig.natConfig.iceEnabled = m_settings.value("iceEnabled").toBool();
    }
    if (m_settings.contains("iceAggressiveNomination")) {
        m_accountConfig.natConfig.iceAggressiveNomination =
                m_settings.value("iceAggressiveNomination").toBool();
    }
    if (m_settings.contains("iceNoRtcp")) {
        m_accountConfig.natConfig.iceNoRtcp = m_settings.value("iceNoRtcp").toBool();
    }
    if (m_settings.contains("iceAlwaysUpdate")) {
        m_accountConfig.natConfig.iceAlwaysUpdate = m_settings.value("iceAlwaysUpdate").toBool();
    }

    if (m_settings.contains("turnEnabled")) {
        m_accountConfig.natConfig.turnEnabled = m_settings.value("turnEnabled").toBool();
    }

    if (m_settings.contains("viaRewriteUse")) {
        m_accountConfig.natConfig.viaRewriteUse = m_settings.value("viaRewriteUse").toBool();
    }
    if (m_settings.contains("sdpNatRewriteUse")) {
        m_accountConfig.natConfig.sdpNatRewriteUse = m_settings.value("sdpNatRewriteUse").toBool();
    }

    if (m_settings.contains("sipOutboundUse")) {
        m_accountConfig.natConfig.sipOutboundUse = m_settings.value("sipOutboundUse").toBool();
    }
    if (m_settings.contains("sipOutboundInstanceId")) {
        m_accountConfig.natConfig.sipOutboundInstanceId =
                m_settings.value("sipOutboundInstanceId").toString().toStdString();
    }
    if (m_settings.contains("sipOutboundRegId")) {
        m_accountConfig.natConfig.sipOutboundRegId =
                m_settings.value("sipOutboundRegId").toString().toStdString();
    }

    m_accountConfig.mediaConfig.rtcpXrEnabled = m_settings.value("rtcpXrEnabled", false).toBool();
    m_accountConfig.mediaConfig.rtcpMuxEnabled = m_settings.value("rtcpMuxEnabled", false).toBool();

    if (!m_ciscoDeviceMac.isEmpty()) {
        ciscoSetup();
    }

    m_settings.endGroup();

    // Authentication setup
    QString auth = m_settings.value(m_account + "/auth").toString();
    if (!auth.isEmpty()) {

        if (!m_settings.childGroups().contains(auth)) {
            qCCritical(lcSIPAccount) << "'auth' contains undefined reference to:" << auth;
            Q_EMIT initialized(false);
            return;
        }

        m_settings.beginGroup(auth);
        QString scheme = m_settings.value("scheme", "Digest").toString();
        QString username = m_settings.value("username").toString();
        QString realm = m_settings.value("realm", "*").toString();
        QString data = m_settings.value("data").toString();
        QString dataType = m_settings.value("type", "plain").toString();
        int dataTypeValue = PJSIP_CRED_DATA_PLAIN_PASSWD;
        if (dataType == "plain") {
            dataTypeValue = PJSIP_CRED_DATA_PLAIN_PASSWD;
        } else if (dataType == "digest") {
            dataTypeValue = PJSIP_CRED_DATA_DIGEST;
        } else {
            qCCritical(lcSIPAccount) << "invalid value for 'type' [plain, digest]:" << dataType;
            Q_EMIT initialized(false);
            return;
        }

        m_settings.endGroup();

        // Allow plain text password for debugging cases
        if (data.isEmpty()) {
            auto &cds = Credentials::instance();
            cds.get(auth + "/secret",
                    [this, auth, scheme, realm, username, dataTypeValue](
                            QKeychain::Error error, const QString &secret, const QString &) {
                        if (error != QKeychain::NoError && error != QKeychain::EntryNotFound) {
                            Q_EMIT initialized(false);
                            return;
                        }

                        if (error == QKeychain::EntryNotFound) {
                            qCWarning(lcSIPAccount)
                                    << "no password available for auth group" << auth
                                    << "- using empty one to trigger authorization";
                        }

                        pj::AuthCredInfo cred(scheme.toStdString(), realm.toStdString(),
                                              username.toStdString(), dataTypeValue,
                                              secret.toStdString());

                        m_accountConfig.sipConfig.authCreds.push_back(cred);

                        finalizeInitialization();
                    });

            return;
        }

        pj::AuthCredInfo cred(scheme.toStdString(), realm.toStdString(), username.toStdString(),
                              dataTypeValue, data.toStdString());

        m_accountConfig.sipConfig.authCreds.push_back(cred);
    }

    finalizeInitialization();
}

bool SIPAccount::activateTransports()
{
    if (m_transportIds.length() != 0) {
        qCCritical(lcSIPAccount) << "transports are already created - skipping";
        return false;
    }

    try {
        if (m_transportNet == TRANSPORT_NET::AUTO || m_transportNet == TRANSPORT_NET::IPv4) {
            if (m_transportType == TRANSPORT_TYPE::TLS) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_TLS, m_transportConfig));
            } else if (m_transportType == TRANSPORT_TYPE::TCP) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_TCP, m_transportConfig));
            } else if (m_transportType == TRANSPORT_TYPE::UDP) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_UDP, m_transportConfig));
            }
        }
        if (m_transportNet == TRANSPORT_NET::AUTO || m_transportNet == TRANSPORT_NET::IPv6) {
            if (m_transportType == TRANSPORT_TYPE::TLS) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_TLS6, m_transportConfig));
            } else if (m_transportType == TRANSPORT_TYPE::TCP) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_TCP6, m_transportConfig));
            } else if (m_transportType == TRANSPORT_TYPE::UDP) {
                m_transportIds.push_back(SIPManager::instance().endpoint().transportCreate(
                        PJSIP_TRANSPORT_UDP6, m_transportConfig));
            }
        }
    } catch (pj::Error &err) {
        qCCritical(lcSIPAccount) << "failed to create transport:" << err.info(false);
        return false;
    }

    return true;
}

void SIPAccount::deactivateTransports()
{
    try {
        setRegistration(false);
    } catch (...) {
    }

    for (auto tid : std::as_const(m_transportIds)) {
        try {
            SIPManager::instance().endpoint().transportClose(tid);
        } catch (...) {
        }
    }

    m_transportIds.clear();
}

void SIPAccount::finalizeInitialization()
{
    try {
        create(m_accountConfig);
    } catch (pj::Error &err) {
        qCCritical(lcSIPAccount) << "failed to create" << m_account << ":" << err.info(false);
        ErrorBus::instance().addFatalError(
                tr("Failed to create %1: %2")
                        .arg(m_account, QString::fromLocal8Bit(err.info(false))));
        Q_EMIT initialized(false);
        return;
    }

    if (isCiscoDevice() && m_ciscoSharedLineEnabled) {
        ciscoSetupSharedLine();
    }

    Q_EMIT initialized(true);
}

QString SIPAccount::call(const QString &number, const QString &contactId,
                         const QString &preferredIdentity, bool silent)
{
    QString sipUrl = toSipUri(number);

    qCInfo(lcSIPAccount) << "DIAL" << sipUrl;

    // Create call
    SIPCall *call = new SIPCall(this, PJSUA_INVALID_ID, contactId, silent);

    pj::CallOpParam prm(true);
    prm.opt.audioCount = 1;
    prm.opt.videoCount = 0;

    generatePreferredIdentityHeader(number, preferredIdentity, prm);

    if (!PhoneNumberUtil::isSipUri(number)) {
        const QString postDialDtmf = number.section(',', 1, -1, QString::SectionIncludeLeadingSep);
        if (!postDialDtmf.isEmpty()) {
            call->setPostDialDtmf(postDialDtmf);
        }
    }

    try {
        call->call(sipUrl, prm);
        m_calls.push_back(call);
        return call->uuid();
    } catch (pj::Error &err) {
        qCCritical(lcSIPAccount) << "Dialing failed:" << err.info();
        delete call;
    }

    return "";
}

long SIPAccount::sendMessage(const QString &recipient, const QString &message,
                             const QString &mimeType)
{
    const auto id = SIPAccount::runningMessageIndex++;
    QString sipUrl = toSipUri(recipient);
    SIPBuddy *foundBuddy = nullptr;

    for (const auto buddy : std::as_const(m_buddies)) {
        if (buddy->uri().compare(sipUrl, Qt::CaseInsensitive) == 0) {
            foundBuddy = buddy;
        }
    }

    if (foundBuddy) {
        pj::SendInstantMessageParam msg;
        msg.contentType = mimeType.toStdString();
        msg.content = message.toStdString();
        msg.userData = (void *)id;

        try {
            foundBuddy->sendInstantMessage(msg);
        } catch (pj::Error &err) {
            qCWarning(lcSIPAccount) << "failed to send message:" << err.info();
        }
    } else {
        qCWarning(lcSIPAccount) << "failed to send message: unknown SIP buddy";
    }

    return id;
}

void SIPAccount::parseMessageCount(const QString &value, quint16 &newMessages, quint16 &oldMessages)
{
    static QRegularExpression messageMatcher("^(\\d+)/(\\d+)\\s+\\((\\d+)/(\\d+)\\)$");

    auto match = messageMatcher.match(value);
    if (match.hasMatch()) {
        bool ok = false;

        newMessages = match.captured(1).toUInt(&ok);
        if (!ok) {
            qCWarning(lcSIPAccount) << "failed to parse 'new message count' from" << value;
        }

        oldMessages = match.captured(2).toUInt(&ok);
        if (!ok) {
            qCWarning(lcSIPAccount) << "failed to parse 'old message count' from" << value;
        }
    }
}

MwiInfo SIPAccount::parseMwiBody(const QString &body)
{
    MwiInfo info;

    QStringList lines = body.split("\r\n");
    for (auto line : std::as_const(lines)) {
        line = line.trimmed().toLower();

        auto colonPos = line.indexOf(":");
        if (colonPos < 0) {
            continue;
        }

        QString key = line.sliced(0, colonPos);
        QString value = line.sliced(colonPos + 1).trimmed();

        if (key == "messages-waiting") {
            info.messagesWaiting = value == "yes";

        } else if (key == "message-account") {
            info.messageAccount = value;

        } else if (key == "voice-message") {
            parseMessageCount(value, info.voiceNew, info.voiceOld);
        }
    }

    return info;
}

void SIPAccount::onMwiInfo(pj::OnMwiInfoParam &prm)
{
    qCDebug(lcSIPAccount) << "received MWI info message - subscription status:" << prm.state;

    if (prm.state == PJSIP_EVSUB_STATE_TERMINATED) {
        return;
    }

    QString fullMsg = QString::fromStdString(prm.rdata.wholeMsg);
    QStringList parts = fullMsg.split("\r\n\r\n");

    if (parts.length() < 2 || parts[1].isEmpty()) {
        qCDebug(lcSIPAccount) << "MWI message body has no payload";
        return;
    }

    bool changed = false;

    auto mwiInfo = parseMwiBody(parts[1]);

    if (mwiInfo.messagesWaiting != m_messagesWaiting) {
        qCInfo(lcSIPAccount) << "Messages waiting:" << mwiInfo.messagesWaiting;
        m_messagesWaiting = mwiInfo.messagesWaiting;
        changed = true;
    }

    if (mwiInfo.voiceNew != m_newVoiceMessages) {
        qCInfo(lcSIPAccount) << "New voice messages:" << mwiInfo.voiceNew;
        m_newVoiceMessages = mwiInfo.voiceNew;
        changed = true;
    }

    if (mwiInfo.voiceOld != m_readVoiceMessages) {
        qCInfo(lcSIPAccount) << "Read voice messages:" << mwiInfo.voiceOld;
        m_readVoiceMessages = mwiInfo.voiceOld;
        changed = true;
    }

    m_messageAccount = mwiInfo.messageAccount;

    if (changed) {
        Q_EMIT voiceMessagesWaitingChanged();
    }
}

bool SIPAccount::callVoiceBox()
{
    if (!m_voiceMailUri.isEmpty()) {
        qCDebug(lcSIPAccount) << "calling voice mail via" << m_voiceMailUri;
        SIPCallManager::instance().call(m_account, m_voiceMailUri);
        return true;

    } else if (!m_messageAccount.isEmpty()) {
        qCDebug(lcSIPAccount) << "calling voice mail via fallback from Message-Account"
                              << m_messageAccount;
        SIPCallManager::instance().call(m_account, m_messageAccount);
        return true;
    }

    qCCritical(lcSIPAccount) << "no voice mail account specified - use voiceMailUri or configure "
                                "MWI/Message-Account to contain one";
    return false;
}

void SIPAccount::onInstantMessageStatus(pj::OnInstantMessageStatusParam &prm)
{
    qCDebug(lcSIPAccount) << "sent message to" << prm.toUri << ", status:" << prm.code << prm.reason
                          << (intptr_t)prm.userData;
}

void SIPAccount::onInstantMessage(pj::OnInstantMessageParam &prm)
{
    qCDebug(lcSIPAccount) << "received message from" << prm.fromUri << ":" << prm.msgBody;
    Q_EMIT messageReceived(prm.fromUri.c_str(), prm.msgBody.c_str(), prm.contentType.c_str());
}

SIPBuddyState::STATUS SIPAccount::buddyStatus(const QString &var)
{
    const QString sipUrl = toSipUri(var);

    if (sipUrl.isEmpty()) {
        return SIPBuddyState::STATUS::UNKNOWN;
    }

    if (const auto buddy = lookupBuddy(sipUrl)) {
        return buddy->status();
    }

    if (!makeSpaceForBuddy()) {
        qCWarning(lcSIPAccount) << "No space for SIP buddy" << sipUrl << "- all" << m_buddies.size()
                                << "buddies wait for availability";
        return SIPBuddyState::STATUS::UNKNOWN;
    }

    createBuddy(sipUrl);
    return SIPBuddyState::STATUS::UNKNOWN;
}

SIPBuddyState::STATUS SIPAccount::knownBuddyStatus(const QString &var) const
{
    const QString sipUrl = toSipUri(var);

    for (const auto *buddy : std::as_const(m_buddies)) {
        if (buddy->uri().compare(sipUrl, Qt::CaseInsensitive) == 0) {
            return buddy->status();
        }
    }

    return SIPBuddyState::STATUS::UNKNOWN;
}

QString SIPAccount::toSipUri(const QString &var) const
{
    static QRegularExpression sugarStripper("[\\s()/\\.-]");
    QString sipUrl;

    if (PhoneNumberUtil::isSipUri(var)) {
        sipUrl = PhoneNumberUtil::bareURI(var);
    } else {
        QString number = var;

        // Remove whitespace, braces, dashes, slashes and dots
        number = number.remove(sugarStripper);

        // Split at the first ","
        number = number.section(',', 0, 0);

        sipUrl = QString("sip:%1@%2").arg(number, m_domain);

        if (!PhoneNumberUtil::isSipUri(sipUrl)) {
            qCCritical(lcSIPAccount) << "invalid SIP URI passed:" << sipUrl;
            sipUrl = "";
        }
    }

    // Add transport to outgoing calls
    if (!sipUrl.isEmpty() && !sipUrl.startsWith("sips:", Qt::CaseInsensitive)
        && !sipUrl.contains("transport=", Qt::CaseInsensitive)) {
        sipUrl = addTransport(sipUrl);
    }

    return sipUrl;
}

void SIPAccount::generatePreferredIdentityHeader(const QString &var,
                                                 const QString &preferredIdentity,
                                                 pj::CallOpParam &prm)
{
    // Convert var to number
    QString number = var;
    if (PhoneNumberUtil::isSipUri(number)) {
        ContactInfo info = PhoneNumberUtil::instance().contactInfoBySipUrl(var);
        number = info.phoneNumber;
    }

    // Feed developer mode "invite headers" section
    m_settings.beginGroup("invite headers");

    auto headers = m_settings.allKeys();
    for (auto &header : std::as_const(headers)) {
        pj::SipHeader h;
        h.hName = header.toStdString();
        h.hValue = m_settings.value(header).toString().toStdString();
        prm.txOption.headers.push_back(h);
        qCWarning(lcSIPAccount) << "adding development header" << header << ":"
                                << m_settings.value(header);
    }

    m_settings.endGroup();

    // Don't do anything special for "default" mode
    if (preferredIdentity == "default") {
        return;
    }

    // Automatic mode, check all preferred identities, if a rewrite is desired
    auto identities = SIPManager::instance().enrolledPreferredIdentities();

    if (preferredIdentity == "auto") {
        for (auto identity : std::as_const(identities)) {
            if (!identity->enabled() || !identity->automatic()) {
                continue;
            }

            if (identity->prefix().isEmpty() || number.startsWith(identity->prefix())) {
                pj::SipHeader h;
                h.hName = "P-Preferred-Identity";
                h.hValue = "tel:" + identity->identity().toStdString();
                prm.txOption.headers.push_back(h);

                qCInfo(lcSIPAccount) << "setting preferred identity for call to " << number
                                     << "to be" << identity->identity();
                break;
            }
        }

        return;
    }

    // Neither "default", nor "auto" -> try to find the desired identity
    for (auto identity : std::as_const(identities)) {
        if (identity->id() == preferredIdentity) {
            pj::SipHeader h;
            h.hName = "P-Preferred-Identity";
            h.hValue = "tel:" + identity->identity().toStdString();
            prm.txOption.headers.push_back(h);

            qCInfo(lcSIPAccount) << "overriding preferred identity for call to " << number
                                 << "to be" << identity->identity();
        }
    }
}

bool SIPAccount::hasAllowGrant(const QString &header, const QString &grant) const
{

    // return header.contains("Allow:");
    static const QRegularExpression regex("Allow: (?<grants>.*?)(\\r\\n?|\\n)");

    const auto matchResult = regex.match(header);
    if (matchResult.hasMatch()) {
        const auto grants = matchResult.captured("grants").split(", ");
        return grants.contains(grant);
    }

    return false;
}

SIPCall *SIPAccount::getCallById(const int callId)
{
    for (auto call : std::as_const(m_calls)) {
        if (call->getId() == callId) {
            return call;
        }
    }

    return nullptr;
}

void SIPAccount::hangup(const int callId)
{
    SIPCall *foundCall = getCallById(callId);

    if (foundCall) {
        pj::CallOpParam prm;
        prm.statusCode = PJSIP_SC_OK;

        try {
            foundCall->hangup(prm);
        } catch (pj::Error &err) {
            qCCritical(lcSIPAccount) << "failed to hangup call" << ":" << err.info(false);
        }
    }
}

void SIPAccount::hold(const int callId)
{
    SIPCall *foundCall = getCallById(callId);

    if (foundCall) {
        foundCall->hold();
    }
}

void SIPAccount::unhold(const int callId)
{
    SIPCall *foundCall = getCallById(callId);

    if (foundCall) {
        foundCall->unhold();
    }
}

void SIPAccount::removeCall(const int callId)
{
    SIPCall *foundCall = getCallById(callId);
    removeCall(foundCall);
}

void SIPAccount::removeCall(SIPCall *call)
{
    if (call) {
        m_calls.removeAll(call);
        call->deleteLater();
    }
}

uint SIPAccount::retryInterval() const
{
    return m_accountConfig.regConfig.retryIntervalSec;
}

void SIPAccount::onIncomingCall(pj::OnIncomingCallParam &iprm)
{
    SIPCall *call = new SIPCall(this, iprm.callId);
    call->setIncoming(true);

    const auto *rxData = static_cast<const pjsip_rx_data *>(iprm.rdata.pjRxData);
    auto *msg = rxData ? rxData->msg_info.msg : nullptr;
    call->parseCallRouting(msg);
    call->parseCallInfo(msg);
    call->parseRemotePartyId(msg);

    try {
        const pj::CallInfo ci = call->getInfo();
        qCInfo(lcSIPAccount) << "Incoming Call:" << ci.remoteUri << " [" << ci.stateText << "]";
    } catch (pj::Error &err) {
        qCWarning(lcSIPAccount) << "failed to get call info for incoming call:" << err.info();
    }

    m_calls.push_back(call);

    Q_EMIT SIPCallManager::instance().incomingCall(call);
}

void SIPAccount::onRegState(pj::OnRegStateParam &prm)
{
    pj::AccountInfo ai;
    try {
        ai = getInfo();
    } catch (pj::Error &err) {
        qCWarning(lcSIPAccount) << "failed to get account info in onRegState:" << err.info();
        return;
    }

    qCInfo(lcSIPAccount).noquote().nospace()
            << "Account " << m_account
            << (ai.regIsActive ? " registered: (code=" : " unregister: (code=") << prm.code << ")";

    // Increase registration count only for fresh registrations
    if (ai.regIsActive && prm.code == PJSIP_SC_OK && prm.expiration > 0) {
        ++m_registrationCount;
    }

    const bool newlyRegistered = !m_isRegistered && ai.regIsActive;

    if (m_isRegistered != ai.regIsActive) {
        m_isRegistered = ai.regIsActive;

        Q_EMIT isRegisteredChanged();
    }

    // Clear out buddies as a re-registration due to network timeouts
    // leaves broken buddies around which do not update their state anymore.
    if (prm.code == PJSIP_SC_OK && prm.expiration > 0 && m_afterResume) {
        m_afterResume = false;
        reinitBuddies();

    } else if (newlyRegistered) {
        // If we're newly registered, pre-existing buddies are not subscribed yet.
        for (auto buddy : std::as_const(m_buddies)) {
            buddy->subscribe();
        }
    }

    if (!m_ciscoDeviceMac.isEmpty() && prm.code == PJSIP_SC_OK && prm.expiration > 0) {
        const auto *rxData = static_cast<const pjsip_rx_data *>(prm.rdata.pjRxData);
        ciscoUpdateSrtpFallback(rxData ? rxData->msg_info.msg : nullptr);
    }

    if (prm.code == PJSIP_SC_UNAUTHORIZED || prm.code == PJSIP_SC_PROXY_AUTHENTICATION_REQUIRED
        || prm.code == PJSIP_SC_FORBIDDEN) {
        Q_EMIT authorizationFailed();
        return;
    }

    if (prm.code == PJSIP_SC_SERVICE_UNAVAILABLE || prm.code == PJSIP_SC_SERVER_TIMEOUT) {
        return;
    }

    if (prm.code >= 400 && prm.code < 600) {
        Q_EMIT connectionError(prm.code, EnumTranslation::instance().sipStatusCode(prm.code));
        return;
    }

    if (!m_useInstantMessagingWithoutCheck && m_isRegistered && m_shallNegotiateCapabilities) {
        pj::SipHeaderVector headers;
        pj::SipHeader contactHeader;
        contactHeader.hName = "Contact";
        contactHeader.hValue = "<"
                + addTransport(QString::fromStdString(m_accountConfig.idUri)).toStdString() + ">";
        headers.push_back(contactHeader);

        pj::SipTxOption opt;
        opt.targetUri = m_accountConfig.regConfig.registrarUri;
        opt.headers = headers;

        m_optionsRequestId = ++SIPAccount::runningMessageIndex;

        pj::SendRequestParam prm;
        prm.method = "OPTIONS";
        prm.txOption = opt;
        prm.userData = reinterpret_cast<void *>(m_optionsRequestId);

        sendRequest(prm);
    }
}

void SIPAccount::onSendRequest(pj::OnSendRequestParam &prm)
{
    const auto requestId = reinterpret_cast<intptr_t>(prm.userData);

    if (requestId != 0 && requestId == m_optionsRequestId) {
        m_optionsRequestId = 0;
        const auto header = QString::fromStdString(prm.e.body.tsxState.src.rdata.wholeMsg);
        m_isInstantMessagingAllowed = hasAllowGrant(header, "MESSAGE");
    }
}

bool SIPAccount::isInstantMessagingAllowed() const
{
    if (m_useInstantMessagingWithoutCheck) {
        return true;
    }
    return m_shallNegotiateCapabilities && m_isInstantMessagingAllowed;
}

QString SIPAccount::addTransport(const QString &in) const
{
    if (m_transportType == TRANSPORT_TYPE::TLS) {
        return in + ";transport=tls";
    } else if (m_transportType == TRANSPORT_TYPE::TCP) {
        return in + ";transport=tcp";
    } else if (m_transportType == TRANSPORT_TYPE::UDP) {
        return in + ";transport=udp";
    }

    return in;
}

void SIPAccount::setCredentials(const QString &password)
{
    QString authGroup = m_settings.value(m_account + "/auth").toString();
    if (authGroup.isEmpty()) {
        qCCritical(lcSIPAccount) << "no auth group specified - bailing out";
        return;
    }

    // Update password in SIP config
    if (m_accountConfig.sipConfig.authCreds.size()) {
        pj::AuthCredInfo &info = m_accountConfig.sipConfig.authCreds.front();
        info.data = password.toStdString();
        try {
            modify(m_accountConfig);
        } catch (pj::Error &err) {
            qCCritical(lcSIPAccount)
                    << "failed to update account config with new password:" << err.info();
        }
    }

    // Update storage
    Credentials::instance().set(
            authGroup + "/secret", password,
            [authGroup](QKeychain::Error error, const QString &, const QString &message) {
                if (error != QKeychain::NoError) {
                    ErrorBus::instance().error(
                            tr("Failed to persist SIP credentials: %1").arg(message));
                }
            });
}

bool SIPAccount::isSignalingEncrypted()
{
    return m_transportType == TRANSPORT_TYPE::TLS;
}

void SIPAccount::reinitBuddies()
{
    if (m_buddies.isEmpty()) {
        return;
    }

    QStringList uris;
    uris.reserve(m_buddies.size());
    for (auto buddy : std::as_const(m_buddies)) {
        uris.push_back(buddy->uri());
    }
    uris.removeDuplicates();

    qCInfo(lcSIPAccount) << "re-subscribing to" << uris.size() << "buddies after re-registration";

    const auto savedBuddies = m_buddies;
    m_buddies.clear();
    qDeleteAll(savedBuddies);

    for (const auto &uri : std::as_const(uris)) {
        createBuddy(uri);
    }

    // Reset state while re-subscribing buddies
    for (const auto &uri : std::as_const(uris)) {
        Q_EMIT SIPManager::instance().buddyStateChanged(uri, SIPBuddyState::UNKNOWN);
    }

    Q_EMIT SIPManager::instance().buddyStateChanged("", SIPBuddyState::UNKNOWN);
}

SIPBuddy *SIPAccount::lookupBuddy(const QString &sipUrl)
{
    for (qsizetype i = 0; i < m_buddies.size(); ++i) {
        if (m_buddies.at(i)->uri().compare(sipUrl, Qt::CaseInsensitive) == 0) {
            m_buddies.move(i, m_buddies.size() - 1);
            return m_buddies.last();
        }
    }

    return nullptr;
}

SIPBuddy *SIPAccount::createBuddy(const QString &sipUrl)
{
    qCDebug(lcSIPAccount) << "Creating SIPBuddy for" << sipUrl << m_buddies.size();
    auto *buddy = new SIPBuddy(this, sipUrl);

    m_buddies.append(buddy);
    if (!buddy->initialize()) {
        m_buddies.removeAll(buddy);
        buddy->deleteLater();
        return nullptr;
    }

    connect(buddy, &SIPBuddy::destroyed, this, [buddy, this]() { m_buddies.removeAll(buddy); });
    return buddy;
}

bool SIPAccount::makeSpaceForBuddy()
{
    if (pjsua_get_buddy_count() < maxBuddies) {
        return true;
    }

    // Cannot destroy buddies waiting for "notify when available"
    const auto it = std::ranges::find_if(
            m_buddies, [](SIPBuddy *buddy) { return !buddy->isSubscribedToStatus(); });
    if (it == m_buddies.end()) {
        return false;
    }

    const auto *buddy = *it;
    qCDebug(lcSIPAccount) << "Removing least recently used SIP buddy" << buddy->uri();
    m_buddies.erase(it);

    // No deleteLater() to free PJSUA slot immediately
    delete buddy;
    return true;
}

SIPAccount::~SIPAccount()
{
    qDeleteAll(m_calls);
    m_calls.clear();
}

void SIPAccount::updatePresenceStateForwarding()
{
    if (isRegistered() && !m_globalStateConnectionContext) {
        // Establish
        m_globalStateConnectionContext = new QObject(this);
        auto &glob = GlobalStateAggregator::instance();

        connect(&glob, &GlobalStateAggregator::presenceStateChanged, m_globalStateConnectionContext,
                [this]() { forwardPresenceState(); });
        connect(&glob, &GlobalStateAggregator::statusTextChanged, m_globalStateConnectionContext,
                [this]() { forwardPresenceState(); });
        forwardPresenceState();

    } else if (!isRegistered() && m_globalStateConnectionContext) {
        // Disconnect
        m_globalStateConnectionContext->deleteLater();
        m_globalStateConnectionContext = nullptr;
    }
}

void SIPAccount::forwardPresenceState()
{
    if (!isRegistered()) {
        return;
    }

    try {
        setOnlineStatus(createPresenceStatusFromGlobal());
    } catch (pj::Error &err) {
        qCWarning(lcSIPAccount) << "failed to forward presence state:" << err.info();
    }
}

pj::PresenceStatus SIPAccount::createPresenceStatusFromGlobal() const
{
    auto &glob = GlobalStateAggregator::instance();

    pj::PresenceStatus pjStatus;
    pjStatus.statusText = glob.statusText().toStdString();

    switch (glob.presenceState()) {

    case PresenceState::State::Unknown:
        pjStatus.status = PJSUA_BUDDY_STATUS_UNKNOWN;
        pjStatus.activity = PJRPID_ACTIVITY_UNKNOWN;
        break;

    case PresenceState::State::Offline:
        pjStatus.status = PJSUA_BUDDY_STATUS_OFFLINE;
        pjStatus.activity = PJRPID_ACTIVITY_UNKNOWN;
        break;

    case PresenceState::State::Away:
        pjStatus.status = PJSUA_BUDDY_STATUS_ONLINE;
        pjStatus.activity = PJRPID_ACTIVITY_AWAY;
        break;

    case PresenceState::State::Busy:
        pjStatus.status = PJSUA_BUDDY_STATUS_ONLINE;
        pjStatus.activity = PJRPID_ACTIVITY_BUSY;
        break;

    case PresenceState::State::Available:
        pjStatus.status = PJSUA_BUDDY_STATUS_ONLINE;
        pjStatus.activity = PJRPID_ACTIVITY_UNKNOWN;
        break;

    case PresenceState::State::Ringing:
        pjStatus.status = PJSUA_BUDDY_STATUS_ONLINE;
        pjStatus.activity = PJRPID_ACTIVITY_UNKNOWN;
        break;
    }

    return pjStatus;
}

void SIPAccount::ciscoSetup()
{
    // Setup based on cisco document OL-25254-01 - sanity check
    if (m_transportType != TRANSPORT_TYPE::TLS) {
        qCWarning(lcSIPAccount) << "Cisco setup requires TLS";
    }
    if (m_accountConfig.mediaConfig.srtpUse == PJMEDIA_SRTP_DISABLED) {
        qCWarning(lcSIPAccount) << "Cisco setup requires sRTP";
    }

    if (m_settings.value("sipOutboundUse", false).toBool()) {
        qCWarning(lcSIPAccount)
                << "Cisco setup expects no RFC 5626 outbound - ignoring sipOutboundUse";
    }
    m_accountConfig.natConfig.sipOutboundUse = 0;

    // Append header parameters behind the >
    m_accountConfig.regConfig.contactParams =
            QString(";+sip.instance=\"<urn:uuid:00000000-0000-0000-0000-%1>\""
                    ";+u.sip!model.ccm.cisco.com=\"%2\"")
                    .arg(m_ciscoDeviceMac.toUpper())
                    .arg(m_ciscoDeviceModel)
                    .toStdString();

    SIPRemoteCc::registerModule();

    // Announce support of Call-Info security status (X-cisco-callinfo),
    // sRTP to RTP fallback (X-cisco-srtp-fallback) and the SIP interface
    // specification 5.1.0.
    pj::SipHeader supported;
    supported.hName = "Supported";
    supported.hValue = "replaces, norefersub, X-cisco-callinfo, X-cisco-srtp-fallback, "
                       "X-cisco-sis-5.1.0";
    m_accountConfig.regConfig.headers.push_back(supported);

    // CUCM crypto suites
    static const std::vector<std::string> ciscoCryptoSuites = {
        "AEAD_AES_256_GCM",
        "AEAD_AES_128_GCM",
        "AES_CM_128_HMAC_SHA1_80",
        "AES_CM_128_HMAC_SHA1_32",
    };

    // Check which of them are available in our pjsip build and filter them
    std::vector<std::string> available;
    try {
        available = SIPManager::instance().endpoint().srtpCryptoEnum();
    } catch (const pj::Error &err) {
        qCWarning(lcSIPAccount) << "failed to enumerate SRTP crypto suites:" << err.info();
    }

    m_accountConfig.mediaConfig.srtpOpt.cryptos.clear();

    for (const auto &name : ciscoCryptoSuites) {
        if (std::find(available.begin(), available.end(), name) == available.end()) {
            qCWarning(lcSIPAccount)
                    << QString::fromStdString(name) << "is not availabe for SRTP - skipping";
            continue;
        }

        pj::SrtpCrypto crypto;
        crypto.name = name;
        crypto.key = "";
        crypto.flags = 0;
        m_accountConfig.mediaConfig.srtpOpt.cryptos.push_back(crypto);
    }

    if (m_accountConfig.mediaConfig.srtpOpt.cryptos.empty()) {
        qCCritical(lcSIPAccount) << "no usable SRTP crypto suite for account" << m_account;
        ErrorBus::instance().addFatalError(
                tr("No usable SRTP crypto suite available for account %1").arg(m_account));
        return;
    }

    // The sRTP to RTP fallback is off until CUCM confirms it for the line in the REGISTER
    // response, see ciscoUpdateSrtpFallback(). Until then we only offer and accept sRTP.
    if (m_accountConfig.mediaConfig.srtpUse != PJMEDIA_SRTP_DISABLED) {
        m_accountConfig.mediaConfig.srtpUse = PJMEDIA_SRTP_MANDATORY;
        m_accountConfig.mediaConfig.srtpOpt.optionalOfferSavp = false;
    }

    qCInfo(lcSIPAccount) << "registering account" << m_account << "as Cisco device model"
                         << m_ciscoDeviceModel << "with MAC" << m_ciscoDeviceMac.toUpper();
}

void SIPAccount::ciscoUpdateSrtpFallback(const pjsip_msg *msg)
{
    if (m_ciscoDeviceMac.isEmpty()
        || m_accountConfig.mediaConfig.srtpUse == PJMEDIA_SRTP_DISABLED) {
        return;
    }

    static const pj_str_t fallbackTag = { const_cast<char *>("X-cisco-srtp-fallback"), 21 };

    bool advertised = false;
    if (msg) {
        const auto *hdr = static_cast<const pjsip_supported_hdr *>(
                pjsip_msg_find_hdr(msg, PJSIP_H_SUPPORTED, nullptr));

        while (hdr && !advertised) {
            for (unsigned i = 0; i < hdr->count; ++i) {
                if (pj_stricmp(&hdr->values[i], &fallbackTag) == 0) {
                    advertised = true;
                    break;
                }
            }

            hdr = static_cast<const pjsip_supported_hdr *>(
                    pjsip_msg_find_hdr(msg, PJSIP_H_SUPPORTED, hdr->next));
        }
    }

    const bool enabled = advertised && isSignalingEncrypted();

    if (enabled == m_ciscoSrtpFallbackEnabled) {
        return;
    }

    if (advertised && !isSignalingEncrypted()) {
        qCWarning(lcSIPAccount) << "ignoring X-cisco-srtp-fallback on insecure signaling for"
                                << m_account;
    }

    m_ciscoSrtpFallbackEnabled = enabled;

    m_accountConfig.mediaConfig.srtpUse = enabled ? PJMEDIA_SRTP_OPTIONAL : PJMEDIA_SRTP_MANDATORY;
    m_accountConfig.mediaConfig.srtpOpt.optionalOfferSavp = enabled;

    try {
        modify(m_accountConfig);
    } catch (const pj::Error &err) {
        qCCritical(lcSIPAccount) << "failed to apply sRTP fallback state:" << err.info();
        return;
    }

    qCInfo(lcSIPAccount) << "Cisco sRTP to RTP fallback" << (enabled ? "enabled" : "disabled")
                         << "for account" << m_account;
}

void SIPAccount::ciscoSetupSharedLine()
{
    if (m_sharedLine) {
        return;
    }

    const QString lineUri = QString::fromStdString(m_accountConfig.idUri);
    if (lineUri.isEmpty()) {
        return;
    }

    m_sharedLine = new SIPSharedLine(this, lineUri);
    if (!m_sharedLine->initialize()) {
        delete m_sharedLine;
        m_sharedLine = nullptr;
    }
}

QString SIPAccount::ciscoRemoteCcTarget() const
{
    return addTransport("sip:" + m_domain);
}

bool SIPAccount::ciscoToggleHuntGroupLogin()
{
    if (!isCiscoDevice()) {
        qCWarning(lcSIPAccount) << "hunt group login requires a Cisco device setup for account"
                                << m_account;
        return false;
    }

    if (!m_isRegistered) {
        qCWarning(lcSIPAccount) << "account" << m_account
                                << "is not registered - not toggling hunt group login";
        return false;
    }

    return SIPRemoteCc::sendSoftKeyEvent(this, "HLog");
}

void SIPAccount::registerCiscoSupportedCapability()
{
    static bool registered = false;
    if (registered) {
        return;
    }

    pjsip_endpoint *endpt = pjsua_get_pjsip_endpt();
    if (!endpt) {
        return;
    }

    static const pj_str_t tags[] = {
        { const_cast<char *>("X-cisco-callinfo"), 16 },
        { const_cast<char *>("X-cisco-srtp-fallback"), 21 },
        { const_cast<char *>("X-cisco-sis-5.1.0"), 17 },
    };
    pjsip_endpt_add_capability(endpt, nullptr, PJSIP_H_SUPPORTED, nullptr, PJ_ARRAY_SIZE(tags),
                               tags);
    registered = true;
}

QString SIPAccount::bargeIntoSharedLine(bool useConferenceBridge)
{
    if (!m_sharedLine || !m_sharedLine->isRemoteInUse()) {
        qCWarning(lcSIPAccount) << "no remote call on the shared line to barge into";
        return "";
    }

    const QString joinValue = m_sharedLine->joinHeaderValue();
    if (joinValue.isEmpty()) {
        qCWarning(lcSIPAccount) << "shared line call is missing dialog identifiers - cannot barge";
        return "";
    }

    const QString sipUrl = addTransport(QString::fromStdString(m_accountConfig.idUri));

    SIPCall *call = new SIPCall(this, PJSUA_INVALID_ID);

    pj::CallOpParam prm(true);
    prm.opt.audioCount = 1;
    prm.opt.videoCount = 0;
    prm.opt.textCount = 0;

    pj::SipHeader joinHeader;
    joinHeader.hName = "Join";
    joinHeader.hValue = joinValue.toStdString();
    prm.txOption.headers.push_back(joinHeader);

    pj::SipHeader callInfo;
    callInfo.hName = "Call-Info";
    callInfo.hValue =
            useConferenceBridge ? "<urn:X-cisco-remotecc:cbarge>" : "<urn:X-cisco-remotecc:barge>";
    prm.txOption.headers.push_back(callInfo);

    try {
        call->call(sipUrl, prm);
        m_calls.push_back(call);

        qCInfo(lcSIPAccount) << (useConferenceBridge ? "cbarge" : "barge")
                             << "into shared line call" << joinValue;

        return call->uuid();
    } catch (pj::Error &err) {
        qCCritical(lcSIPAccount) << (useConferenceBridge ? "cbarge" : "barge")
                                 << "into shared line call" << joinValue << "failed";
        delete call;
    }

    return "";
}

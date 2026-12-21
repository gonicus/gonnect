#include <QtDBus/QDBusConnection>

#ifdef Q_OS_LINUX
#  include "DBusActivationAdapter.h"
#  include "DBusActivationInterface.h"
#  include "GOnnectDBusAPI.h"
#endif

#ifdef Q_OS_WINDOWS
#  include <QDataStream>
#  include <QLocalServer>
#  include <QLocalSocket>
#  include <windows.h>
#endif

#include "GlobalShortcuts.h"
#include "StateManager.h"
#include "SIPCallManager.h"
#include "SIPManager.h"
#include "Application.h"
#include "CallHistory.h"
#include "GlobalCallState.h"
#include "ExternalMediaManager.h"
#include "NetworkHelper.h"
#include "ViewHelper.h"

Q_LOGGING_CATEGORY(lcStateHandling, "gonnect.state")

using namespace Qt::Literals::StringLiterals;

StateManager::StateManager(QObject *parent) : QObject(parent)
{
#if !defined(MULTI_INSTANCE)

#  ifdef Q_OS_LINUX
    m_activationAdapter = new DBusActivationAdapter(this);
    m_apiEndpoint = new GOnnectDBusAPI(this);

    auto con = QDBusConnection::sessionBus();
    if (con.isConnected()) {
        m_isFirstInstance =
                con.registerObject(FLATPAK_APP_PATH, this) && con.registerService(FLATPAK_APP_ID);
    }
#  endif

#  ifdef Q_OS_WINDOWS
    m_instanceMutex = ::CreateMutexW(nullptr, FALSE, L"Local\\de.gonicus.gonnect");

    if (m_instanceMutex) {

        if (::GetLastError() == ERROR_ALREADY_EXISTS) {
            m_isFirstInstance = false;
            ::CloseHandle(m_instanceMutex);
            m_instanceMutex = nullptr;
        } else {
            m_instanceServer = new QLocalServer(this);
            m_instanceServer->setSocketOptions(QLocalServer::UserAccessOption);

            connect(m_instanceServer, &QLocalServer::newConnection, this,
                    &StateManager::handleInstanceConnection);

            if (!m_instanceServer->listen(instanceServerName())) {
                qCWarning(lcStateHandling)
                        << "unable to listen for new instances:" << m_instanceServer->errorString();
            }
        }

    } else {
        qCWarning(lcStateHandling) << "failed to create instance mutex:" << ::GetLastError();
    }
#  endif

#endif
}

bool StateManager::globalShortcutsSupported() const
{
    return GlobalShortcuts::instance().isSupported();
}

QVariantMap StateManager::globalShortcuts() const
{
    QVariantMap res;
    auto gcs = GlobalShortcuts::instance().shortcuts();

    for (auto &gc : std::as_const(gcs)) {
        QVariantMap info = { { "description", gc->description },
                             { "trigger", gc->triggerDescription } };
        res.insert(gc->id, info);
    }

    return res;
}

void StateManager::initialize()
{
    m_inhibitHelper = &InhibitHelper::instance();
    connect(m_inhibitHelper, &InhibitHelper::stateChanged, this,
            &StateManager::sessionStateChanged);

    connect(&GlobalCallState::instance(), &GlobalCallState::globalCallStateChanged, this,
            &StateManager::updateInhibitState);
    auto &globalShortcuts = GlobalShortcuts::instance();

    QList<Shortcut> shortcuts = {
        { "dial",
          { { "description", tr("Show dial window and focus search field") },
            { "preferred_trigger", "CTRL+ALT+K" } } },
        { "hangup",
          { { "description", tr("End all calls") }, { "preferred_trigger", "CTRL+ALT+E" } } },
        { "redial",
          { { "description", tr("Redial last outgoing call") },
            { "preferred_trigger", "CTRL+ALT+R" } } },
        { "toggle-hold",
          { { "description", tr("Toggle hold") }, { "preferred_trigger", "CTRL+ALT+M" } } },
    };

    globalShortcuts.setShortcuts(shortcuts);

    connect(&globalShortcuts, &GlobalShortcuts::initialized, this,
            &StateManager::globalShortcutsSupportedChanged);
    connect(&globalShortcuts, &GlobalShortcuts::shortcutsChanged, this,
            &StateManager::globalShortcutsChanged);
    connect(&globalShortcuts, &GlobalShortcuts::activated, this, [](const QString &action) {
        auto &cm = SIPCallManager::instance();
        if (action == "dial") {
            static_cast<Application *>(Application::instance())->rootWindow()->show();
            static_cast<Application *>(Application::instance())->rootWindow()->raise();
            Q_EMIT ViewHelper::instance().activateSearch();
        } else if (action == "hangup") {
            cm.endAllCalls();
        } else if (action == "redial") {
            auto ci = CallHistory::instance().lastOutgoingSipInfo();
            SIPCallManager::instance().call(ci.sipUrl);
        } else if (action == "toggle-hold") {
            cm.toggleHold();
        }
    });
    connect(&NetworkHelper::instance(), &NetworkHelper::connectivityChanged, this, []() {
        if (NetworkHelper::instance().hasConnectivity()) {
            SIPManager::instance().handleNetworkChanged();
        }
    });
}

void StateManager::initializeSip()
{
    auto &cm = SIPCallManager::instance();
    connect(&cm, &SIPCallManager::activeCallsChanged, this, [this]() {
        if (SIPCallManager::instance().activeCalls() == 0) {
            m_inhibitHelper->release();
        }
    });
}

void StateManager::restart()
{
    qApp->exit(RESTART_CODE);
}

void StateManager::shutdown()
{
    if (SIPCallManager::instance().activeCalls() == 0) {
        m_inhibitHelper->release();
    }

#ifdef Q_OS_LINUX
    auto con = QDBusConnection::sessionBus();
    if (con.isConnected()) {
        con.unregisterObject(FLATPAK_APP_PATH, QDBusConnection::UnregisterTree);
        con.unregisterService(FLATPAK_APP_ID);
    }
#endif

#ifdef Q_OS_WINDOWS
    if (m_instanceServer) {
        m_instanceServer->close();
        m_instanceServer->deleteLater();
        m_instanceServer = nullptr;
    }

    if (m_instanceMutex) {
        ::CloseHandle(m_instanceMutex);
        m_instanceMutex = nullptr;
    }
#endif
}

void StateManager::inhibitScreenSaver()
{
    if (m_inhibitHelper) {
        m_inhibitHelper->inhibitScreenSaver(QApplication::applicationName(),
                                            tr("Phone calls are active"));
    }
}

void StateManager::releaseScreenSaver()
{
    if (m_inhibitHelper) {
        m_inhibitHelper->releaseScreenSaver();
    }
}

void StateManager::sessionStateChanged(bool, InhibitHelper::InhibitState state)
{
    if (state == InhibitHelper::InhibitState::QUERY_END) {

        // If there are active calls, inhibit session changes that would interrupt
        // the call. That allows (at least for ~60s) for a reaction of the user.
        const unsigned activeCalls = SIPCallManager::instance().activeCalls();
        if (activeCalls && !m_inhibitHelper->inhibitActive()) {
            qCDebug(lcStateHandling)
                    << "trying to inhibit session due to" << activeCalls << "active calls";
            m_inhibitHelper->inhibit(
                    InhibitHelper::InhibitFlag::IDLE | InhibitHelper::InhibitFlag::LOGOUT
                            | InhibitHelper::InhibitFlag::SUSPEND
                            | InhibitHelper::InhibitFlag::USER_SWITCH,
                    QObject::tr("There are %n active call(s).", "calls", activeCalls));
        } else {
            m_inhibitHelper->queryEndResponse();
        }

    } else if (state == InhibitHelper::InhibitState::ENDING) {
        SIPManager::instance().suspend();
    }
}

void StateManager::sendArguments(const QStringList &args)
{
#ifdef Q_OS_LINUX
    auto con = QDBusConnection::sessionBus();
    if (con.isConnected()) {
        QVariantList vlArgs;
        for (auto &arg : std::as_const(args)) {
            vlArgs << arg;
        }

        OrgFreedesktopApplicationInterface actionInterface(FLATPAK_APP_ID, FLATPAK_APP_PATH, con,
                                                           this);

        actionInterface.ActivateAction("invoke", vlArgs, {});
    }
#elifdef Q_OS_WINDOWS
    ::AllowSetForegroundWindow(ASFW_ANY);

    QLocalSocket socket;
    socket.connectToServer(instanceServerName());
    if (!socket.waitForConnected(2000)) {
        qCWarning(lcStateHandling)
                << "unable to send arguments to running instance:" << socket.errorString();
        return;
    }

    QDataStream out(&socket);
    out << args;
    socket.waitForBytesWritten(2000);

    if (socket.state() == QLocalSocket::ConnectedState) {
        socket.waitForDisconnected(2000);
    }
#else
    Q_UNUSED(args)
#endif
}

void StateManager::Activate(const QVariantMap &)
{
    auto rootWindow = static_cast<Application *>(Application::instance())->rootWindow();

    rootWindow->show();
#ifdef Q_OS_WINDOWS
    rootWindow->raise();
    rootWindow->requestActivate();
#endif
}

void StateManager::ActivateAction(const QString &action_name, const QVariantList &parameter,
                                  const QVariantMap &platform_data)
{
    Q_UNUSED(platform_data)

    // Default action for invoke is to try dialing a number
    if (action_name == "invoke") {
        QStringList args = QVariant(parameter).toStringList();
        handleInvoke(args);
    } else if (action_name == "Show") {
        static_cast<Application *>(Application::instance())->rootWindow()->show();
    } else if (action_name == "Hangup") {
        SIPCallManager::instance().endAllCalls();
    } else if (action_name == "refreshIdentities") {
        SIPManager::instance().initializePreferredIdentities();
    } else {
        qCWarning(lcStateHandling) << "unknown activation action" << action_name;
    }
}

void StateManager::handleInvoke(const QStringList &parameter)
{
    if (!static_cast<Application *>(Application::instance())->isInitialzied()) {
        m_pendingInvocations.push_back(parameter);
        return;
    }

    for (auto &value : std::as_const(parameter)) {
        if (value == "--show") {
            static_cast<Application *>(Application::instance())->rootWindow()->show();
        } else if (value == "--hangup") {
            SIPCallManager::instance().endAllCalls();
        } else if (value.startsWith("go:")) {
            handleGoUrl(value);
            break;
        } else {
            SIPCallManager::instance().call(value);
            break;
        }
    }
}

void StateManager::handlePendingInvoke()
{
    const auto pendingInvocations = std::exchange(m_pendingInvocations, {});
    for (const auto &args : std::as_const(pendingInvocations)) {
        StateManager::instance().handleInvoke(args);
    }
}

void StateManager::updateInhibitState()
{
    typedef ICallState::State State;

    const auto state = GlobalCallState::instance().globalCallState();
    const auto changeMask = m_oldCallState ^ state;

    m_oldCallState = state;
    if (changeMask & State::RingingIncoming) {
        if (state & State::RingingIncoming) {
            qCInfo(lcStateHandling) << "ringing - pausing external media";
            ExternalMediaManager::instance().pause();
        }
    }

    if (changeMask & State::RingingOutgoing) {
        if (state & State::RingingOutgoing) {
            qCInfo(lcStateHandling) << "ringing - pausing external media";
            ExternalMediaManager::instance().pause();
        }
    }

    if (changeMask & State::CallActive) {
        if (state & State::CallActive) {
            qCInfo(lcStateHandling) << "call active - inhibit screensaver, pausing external media";
            inhibitScreenSaver();
            ExternalMediaManager::instance().pause();
        } else {
            qCInfo(lcStateHandling) << "call ended - release screensaver, resuming external media";
            releaseScreenSaver();
            ExternalMediaManager::instance().resume();
        }
    }
}

void StateManager::Open(const QStringList &args, const QVariantMap &)
{
    if (args.length()) {
        QVariantList vArgs;
        for (auto &arg : std::as_const(args)) {
            vArgs.push_back(arg);
        }
        ActivateAction("invoke", vArgs, {});
    } else {
        static_cast<Application *>(Application::instance())->rootWindow()->show();
    }
}

void StateManager::handleGoUrl(const QString &url)
{
    auto goUrl = QUrl(url);
    auto host = goUrl.host();
    auto path = goUrl.path();

    if (host.isEmpty() && !path.isEmpty()) {
        qCInfo(lcStateHandling) << "requesting meeting" << path;
        ViewHelper::instance().requestMeeting(path);
    }
}

#ifdef Q_OS_WINDOWS
QString StateManager::instanceServerName()
{
    DWORD sessionId = 0;
    ::ProcessIdToSessionId(::GetCurrentProcessId(), &sessionId);
    return u"de.gonicus.gonnect-%1"_s.arg(sessionId);
}

void StateManager::handleInstanceConnection()
{
    while (auto socket = m_instanceServer->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, this,
                [this, socket]() { readInstanceArguments(socket); });

        if (socket->bytesAvailable()) {
            readInstanceArguments(socket);
        }
    }
}

void StateManager::readInstanceArguments(QLocalSocket *socket)
{
    QDataStream in(socket);
    in.startTransaction();

    QStringList args;
    in >> args;
    if (!in.commitTransaction()) {
        return;
    }

    socket->disconnectFromServer();

    if (args.isEmpty()) {
        Activate({});
    } else {
        auto vArgs = std::ranges::to<QVariantList>(args);
        ActivateAction("invoke", vArgs, {});
    }
}
#endif
